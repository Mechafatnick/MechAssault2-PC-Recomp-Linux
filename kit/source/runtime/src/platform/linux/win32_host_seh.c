/* win32_host_seh.c -- Windows' vectored exception handling, on POSIX signals (win32_host.h, "Exceptions").
 *
 * The runtime traps device registers (NV2A, APU, OHCI) by leaving their pages inaccessible: a guest access faults,
 * a vectored handler decodes the instruction against the CONTEXT, services it, moves Rip past it and continues.
 * Watchpoints step the next instruction with the trap flag. Here the fault is a signal: its ucontext becomes the
 * x64 CONTEXT (general registers, flags, the FXSAVE area -- the same 512 bytes in both), the handlers run in the
 * order AddVectoredExceptionHandler set, and EXCEPTION_CONTINUE_EXECUTION writes the CONTEXT back into the ucontext
 * the kernel resumes from. Nothing handled it: the unhandled-exception filter (the crash report), then the
 * signal's previous disposition. */
#include <windows.h>
#include <signal.h>
#include <ucontext.h>
#include <execinfo.h>
#include <dlfcn.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>

#define MAXVEH 32

typedef struct { PVECTORED_EXCEPTION_HANDLER fn; int used; } Veh;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static Veh s_slot[MAXVEH];
static Veh *volatile s_order[MAXVEH];     /* dispatch order; s_count entries */
static volatile int s_count;
static LPTOP_LEVEL_EXCEPTION_FILTER volatile s_filter;
static struct sigaction s_old[NSIG];
static int s_installed;

static const int s_signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP };
static void install(void);

/* ---- CONTEXT <-> ucontext ------------------------------------------------------------------------------------- */
static void ctx_from_uc(CONTEXT *c, const ucontext_t *uc)
{
    const greg_t *g = uc->uc_mcontext.gregs;
    memset(c, 0, sizeof *c);
    c->ContextFlags = CONTEXT_FULL | CONTEXT_SEGMENTS;
    c->Rax = (uint64_t)g[REG_RAX]; c->Rcx = (uint64_t)g[REG_RCX]; c->Rdx = (uint64_t)g[REG_RDX];
    c->Rbx = (uint64_t)g[REG_RBX]; c->Rsp = (uint64_t)g[REG_RSP]; c->Rbp = (uint64_t)g[REG_RBP];
    c->Rsi = (uint64_t)g[REG_RSI]; c->Rdi = (uint64_t)g[REG_RDI];
    c->R8 = (uint64_t)g[REG_R8];   c->R9 = (uint64_t)g[REG_R9];   c->R10 = (uint64_t)g[REG_R10];
    c->R11 = (uint64_t)g[REG_R11]; c->R12 = (uint64_t)g[REG_R12]; c->R13 = (uint64_t)g[REG_R13];
    c->R14 = (uint64_t)g[REG_R14]; c->R15 = (uint64_t)g[REG_R15];
    c->Rip = (uint64_t)g[REG_RIP];
    c->EFlags = (DWORD)g[REG_EFL];
    c->SegCs = (WORD)(g[REG_CSGSFS] & 0xFFFF);
    c->SegGs = (WORD)((g[REG_CSGSFS] >> 16) & 0xFFFF);
    c->SegFs = (WORD)((g[REG_CSGSFS] >> 32) & 0xFFFF);
    if (uc->uc_mcontext.fpregs) {
        /* glibc's _libc_fpstate is the FXSAVE image, as XMM_SAVE_AREA32 is. */
        memcpy(&c->FltSave, uc->uc_mcontext.fpregs, sizeof c->FltSave);
        c->MxCsr = c->FltSave.MxCsr;
    }
}

static void uc_from_ctx(ucontext_t *uc, const CONTEXT *c)
{
    greg_t *g = uc->uc_mcontext.gregs;
    g[REG_RAX] = (greg_t)c->Rax; g[REG_RCX] = (greg_t)c->Rcx; g[REG_RDX] = (greg_t)c->Rdx;
    g[REG_RBX] = (greg_t)c->Rbx; g[REG_RSP] = (greg_t)c->Rsp; g[REG_RBP] = (greg_t)c->Rbp;
    g[REG_RSI] = (greg_t)c->Rsi; g[REG_RDI] = (greg_t)c->Rdi;
    g[REG_R8] = (greg_t)c->R8;   g[REG_R9] = (greg_t)c->R9;   g[REG_R10] = (greg_t)c->R10;
    g[REG_R11] = (greg_t)c->R11; g[REG_R12] = (greg_t)c->R12; g[REG_R13] = (greg_t)c->R13;
    g[REG_R14] = (greg_t)c->R14; g[REG_R15] = (greg_t)c->R15;
    g[REG_RIP] = (greg_t)c->Rip;
    /* The flags a program may change (arithmetic, direction, trap); the kernel keeps the rest. */
    g[REG_EFL] = (greg_t)(((uint64_t)g[REG_EFL] & ~0xDD5ull) | (c->EFlags & 0xDD5u));
    if (uc->uc_mcontext.fpregs && (c->ContextFlags & CONTEXT_FLOATING_POINT & ~CONTEXT_AMD64)) {
        XMM_SAVE_AREA32 f = c->FltSave;
        f.MxCsr = c->MxCsr;
        memcpy(uc->uc_mcontext.fpregs, &f, sizeof f);
    }
}

/* ---- Dispatch ------------------------------------------------------------------------------------------------ */
static LONG dispatch(EXCEPTION_POINTERS *ep)
{
    Veh *list[MAXVEH];
    int i, n = s_count;
    if (n > MAXVEH) n = MAXVEH;
    for (i = 0; i < n; i++) list[i] = s_order[i];
    for (i = 0; i < n; i++) {
        PVECTORED_EXCEPTION_HANDLER fn = list[i] ? list[i]->fn : NULL;
        if (fn && list[i]->used && fn(ep) == EXCEPTION_CONTINUE_EXECUTION) return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void record_from_signal(EXCEPTION_RECORD *r, CONTEXT *c, int sig, const siginfo_t *si, const ucontext_t *uc)
{
    memset(r, 0, sizeof *r);
    switch (sig) {
    case SIGSEGV:
    case SIGBUS: {
        unsigned long err = (unsigned long)uc->uc_mcontext.gregs[REG_ERR];
        r->ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
        r->NumberParameters = 2;
        /* The page-fault error code: bit 1 a write, bit 4 an instruction fetch. */
        r->ExceptionInformation[0] = (err & 0x10) ? 8 : (err & 0x2) ? 1 : 0;
        r->ExceptionInformation[1] = (ULONG_PTR)si->si_addr;
        break;
    }
    case SIGILL:
        r->ExceptionCode = si->si_code == ILL_PRVOPC ? EXCEPTION_PRIV_INSTRUCTION : EXCEPTION_ILLEGAL_INSTRUCTION;
        break;
    case SIGFPE:
        switch (si->si_code) {
        case FPE_INTDIV: r->ExceptionCode = EXCEPTION_INT_DIVIDE_BY_ZERO; break;
        case FPE_INTOVF: r->ExceptionCode = EXCEPTION_INT_OVERFLOW; break;
        case FPE_FLTDIV: r->ExceptionCode = EXCEPTION_FLT_DIVIDE_BY_ZERO; break;
        case FPE_FLTOVF: r->ExceptionCode = EXCEPTION_FLT_OVERFLOW; break;
        case FPE_FLTUND: r->ExceptionCode = EXCEPTION_FLT_UNDERFLOW; break;
        case FPE_FLTRES: r->ExceptionCode = EXCEPTION_FLT_INEXACT_RESULT; break;
        default:         r->ExceptionCode = EXCEPTION_FLT_INVALID_OPERATION; break;
        }
        break;
    case SIGTRAP:
        if (si->si_code == TRAP_TRACE || (c->EFlags & 0x100u)) {
            r->ExceptionCode = EXCEPTION_SINGLE_STEP;
            c->Dr6 = 0x4000;               /* BS: a single step, no debug register hit */
        } else {
            /* int3: Windows reports the breakpoint's own address; the kernel the one after it. */
            r->ExceptionCode = EXCEPTION_BREAKPOINT;
            c->Rip -= 1;
            r->NumberParameters = 1;
        }
        break;
    }
    r->ExceptionAddress = (PVOID)(uintptr_t)c->Rip;
}

static void pass_on(int sig, siginfo_t *si, void *uc)
{
    struct sigaction *old = &s_old[sig];
    if ((old->sa_flags & SA_SIGINFO) && old->sa_sigaction) { old->sa_sigaction(sig, si, uc); return; }
    if (old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN && old->sa_handler) { old->sa_handler(sig); return; }
    /* The default: the process ends on this signal (a core where enabled), as Windows ends it on the exception. */
    {
        sigset_t s;
        signal(sig, SIG_DFL);
        sigemptyset(&s);
        sigaddset(&s, sig);
        pthread_sigmask(SIG_UNBLOCK, &s, NULL);
        raise(sig);
    }
}

/* ---- __try / __except (msvc_compat.h): a per-thread stack of guarded blocks ------------------------------- */
static __thread ma2_seh_frame *t_seh;
static __thread unsigned t_seh_code;

ma2_seh_frame *ma2_seh_push(ma2_seh_frame *f)
{
    pthread_mutex_lock(&s_lock);
    install();
    pthread_mutex_unlock(&s_lock);
    if (t_seh != f) { f->prev = t_seh; t_seh = f; }
    return f;
}

void ma2_seh_pop(ma2_seh_frame *f)
{
    if (t_seh == f) t_seh = f->prev;
}

unsigned ma2_seh_code(void) { return t_seh_code; }

static void on_signal(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = (ucontext_t *)ucv;
    int saved = errno;
    EXCEPTION_RECORD rec;
    CONTEXT ctx;
    EXCEPTION_POINTERS ep;
    LPTOP_LEVEL_EXCEPTION_FILTER filter;

    ctx_from_uc(&ctx, uc);
    record_from_signal(&rec, &ctx, sig, si, uc);
    ep.ExceptionRecord = &rec;
    ep.ContextRecord = &ctx;
    if (dispatch(&ep) == EXCEPTION_CONTINUE_EXECUTION) {
        uc_from_ctx(uc, &ctx);
        errno = saved;
        return;
    }
    /* The innermost __try block of this thread: back to its __except (siglongjmp restores the signal mask). */
    if (t_seh) {
        ma2_seh_frame *f = t_seh;
        t_seh = f->prev;
        t_seh_code = rec.ExceptionCode;
        errno = saved;
        siglongjmp(f->jb, 1);
    }
    filter = s_filter;
    if (filter) {
        LONG r = filter(&ep);
        if (r == EXCEPTION_CONTINUE_EXECUTION) {
            uc_from_ctx(uc, &ctx);
            errno = saved;
            return;
        }
        if (r == EXCEPTION_EXECUTE_HANDLER) _exit(3);   /* the filter has reported it: end, as Windows does */
    }
    errno = saved;
    pass_on(sig, si, ucv);
}

static void install(void)    /* s_lock held */
{
    struct sigaction sa;
    size_t i;
    if (s_installed) return;
    s_installed = 1;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    /* NODEFER: a handler may fault in turn (a nested trap), as a vectored handler can on Windows. */
    sa.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < sizeof s_signals / sizeof s_signals[0]; i++) sigaction(s_signals[i], &sa, &s_old[s_signals[i]]);
}

PVOID AddVectoredExceptionHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler)
{
    Veh *v = NULL;
    int i;
    if (!handler) return NULL;
    pthread_mutex_lock(&s_lock);
    install();
    for (i = 0; i < MAXVEH && s_slot[i].used; i++) {}
    if (i < MAXVEH && s_count < MAXVEH) {
        v = &s_slot[i];
        v->fn = handler;
        v->used = 1;
        if (first) {
            for (i = s_count; i > 0; i--) s_order[i] = s_order[i - 1];
            s_order[0] = v;
        } else s_order[s_count] = v;
        __atomic_store_n(&s_count, s_count + 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&s_lock);
    return v;
}

ULONG RemoveVectoredExceptionHandler(PVOID h)
{
    Veh *v = (Veh *)h;
    int i, j;
    ULONG found = 0;
    if (!v) return 0;
    pthread_mutex_lock(&s_lock);
    for (i = 0; i < s_count; i++) {
        if (s_order[i] != v) continue;
        for (j = i; j + 1 < s_count; j++) s_order[j] = s_order[j + 1];
        __atomic_store_n(&s_count, s_count - 1, __ATOMIC_RELEASE);
        v->used = 0;
        found = 1;
        break;
    }
    pthread_mutex_unlock(&s_lock);
    return found;
}

PVOID AddVectoredContinueHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler)
{
    (void)first; (void)handler;
    return (PVOID)(uintptr_t)1;
}
ULONG RemoveVectoredContinueHandler(PVOID handle) { (void)handle; return 1; }

LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
    LPTOP_LEVEL_EXCEPTION_FILTER old;
    pthread_mutex_lock(&s_lock);
    install();
    old = s_filter;
    s_filter = filter;
    pthread_mutex_unlock(&s_lock);
    return old;
}

LONG UnhandledExceptionFilter(struct _EXCEPTION_POINTERS *info) { (void)info; return EXCEPTION_CONTINUE_SEARCH; }

VOID RtlCaptureContext(PCONTEXT context)
{
    ucontext_t uc;
    if (!context) return;
    getcontext(&uc);
    ctx_from_uc(context, &uc);
}

/* A software exception: the handlers see the caller's registers; continuing returns to the caller. */
VOID RaiseException(DWORD code, DWORD flags, DWORD nargs, const ULONG_PTR *args)
{
    EXCEPTION_RECORD rec;
    CONTEXT ctx;
    EXCEPTION_POINTERS ep;
    LPTOP_LEVEL_EXCEPTION_FILTER filter;
    DWORD i;
    memset(&rec, 0, sizeof rec);
    rec.ExceptionCode = code;
    rec.ExceptionFlags = flags;
    rec.ExceptionAddress = __builtin_return_address(0);
    rec.NumberParameters = nargs > EXCEPTION_MAXIMUM_PARAMETERS ? EXCEPTION_MAXIMUM_PARAMETERS : nargs;
    for (i = 0; args && i < rec.NumberParameters; i++) rec.ExceptionInformation[i] = args[i];
    RtlCaptureContext(&ctx);
    ctx.Rip = (uint64_t)(uintptr_t)rec.ExceptionAddress;
    ep.ExceptionRecord = &rec;
    ep.ContextRecord = &ctx;
    if (dispatch(&ep) == EXCEPTION_CONTINUE_EXECUTION && !(flags & EXCEPTION_NONCONTINUABLE)) return;
    filter = s_filter;
    if (filter && filter(&ep) == EXCEPTION_CONTINUE_EXECUTION && !(flags & EXCEPTION_NONCONTINUABLE)) return;
    fprintf(stderr, "[win32] unhandled exception 0x%08X at %p\n", (unsigned)code, rec.ExceptionAddress);
    fflush(stderr);
    abort();
}

USHORT RtlCaptureStackBackTrace(ULONG skip, ULONG count, PVOID *frames, PULONG hash)
{
    void *buf[128];
    int n, i, out = 0;
    if (hash) *hash = 0;
    if (!frames || !count) return 0;
    n = backtrace(buf, 128);
    for (i = (int)skip + 1; i < n && out < (int)count; i++) frames[out++] = buf[i];
    if (hash) for (i = 0; i < out; i++) *hash += (ULONG)(uintptr_t)frames[i];
    return (USHORT)out;
}

BOOL SetThreadStackGuarantee(PULONG size) { if (size) *size = 0; return TRUE; }

BOOL GetThreadContext(HANDLE thread, LPCONTEXT context)
{
    (void)thread; (void)context;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL SetThreadContext(HANDLE thread, const CONTEXT *context)
{
    (void)thread; (void)context;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

PRUNTIME_FUNCTION RtlLookupFunctionEntry(DWORD64 pc, PDWORD64 image_base, PVOID history)
{
    (void)pc; (void)history;
    if (image_base) *image_base = 0;
    return NULL;
}

PVOID RtlVirtualUnwind(DWORD type, DWORD64 image_base, DWORD64 pc, PRUNTIME_FUNCTION fn, PCONTEXT context,
                       PVOID *handler_data, PDWORD64 establisher, PVOID pointers)
{
    (void)type; (void)image_base; (void)pc; (void)fn; (void)context; (void)pointers;
    if (handler_data) *handler_data = NULL;
    if (establisher) *establisher = 0;
    return NULL;
}

HANDLE CreateToolhelp32Snapshot(DWORD flags, DWORD pid)
{
    (void)flags; (void)pid;
    SetLastError(ERROR_NOT_SUPPORTED);
    return INVALID_HANDLE_VALUE;
}
BOOL Thread32First(HANDLE snap, LPTHREADENTRY32 entry) { (void)snap; (void)entry; return FALSE; }
BOOL Thread32Next(HANDLE snap, LPTHREADENTRY32 entry) { (void)snap; (void)entry; return FALSE; }

/* ---- dbghelp ------------------------------------------------------------------------------------------------- */
DWORD SymSetOptions(DWORD options) { return options; }
BOOL SymInitialize(HANDLE process, PCSTR search_path, BOOL invade) { (void)process; (void)search_path; (void)invade; return TRUE; }
BOOL SymCleanup(HANDLE process) { (void)process; return TRUE; }

BOOL SymFromAddr(HANDLE process, DWORD64 address, PDWORD64 displacement, PSYMBOL_INFO symbol)
{
    Dl_info info;
    (void)process;
    if (!symbol || !dladdr((void *)(uintptr_t)address, &info) || !info.dli_sname) return FALSE;
    snprintf(symbol->Name, symbol->MaxNameLen ? symbol->MaxNameLen : 1, "%s", info.dli_sname);
    symbol->NameLen = (ULONG)strlen(symbol->Name);
    symbol->Address = (uint64_t)(uintptr_t)info.dli_saddr;
    symbol->ModBase = (uint64_t)(uintptr_t)info.dli_fbase;
    if (displacement) *displacement = address - symbol->Address;
    return TRUE;
}

BOOL MiniDumpWriteDump(HANDLE process, DWORD pid, HANDLE file, MINIDUMP_TYPE type,
                       PMINIDUMP_EXCEPTION_INFORMATION exception, PVOID user_stream, PVOID callback)
{
    (void)process; (void)pid; (void)file; (void)type; (void)exception; (void)user_stream; (void)callback;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

int ma2_seh_call(int (*fn)(void *), void *arg, int on_fault)
{
    volatile int r = on_fault;
    __try { r = fn(arg); } __except (EXCEPTION_EXECUTE_HANDLER) { r = on_fault; }
    return r;
}
