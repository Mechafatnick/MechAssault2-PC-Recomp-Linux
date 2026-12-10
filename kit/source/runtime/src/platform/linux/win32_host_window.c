/* win32_host_window.c -- windows, messages, keyboard, mouse, displays and XInput on SDL3 (win32_host_window.h).
 *
 * How it fits together:
 *   - One thread of this layer's own ("the UI thread") initializes SDL's video and owns it: it is SDL's main thread,
 *     it waits for SDL events and turns each into the Win32 messages Windows would post, onto the queue of the thread
 *     that created the window. Every other SDL video call made on behalf of the Windows code is run on it
 *     (SDL_RunOnMainThread), so the game's threads can create, move and pump windows as they do on Windows.
 *   - An HWND is the SDL_Window: DXVK's native build takes it as the window for the swap chain.
 *   - Each thread has a message queue; PeekMessage, GetMessage and MsgWaitForMultipleObjectsEx read it, and the window
 *     procedure runs on that thread in DispatchMessage, exactly as on Windows. The UI thread never runs game code.
 *   - Sizes and positions are in pixels (SDL's pixel density applied), and a window's frame is not counted: its
 *     window rectangle is its client rectangle.
 *   - Raw mouse input (WM_INPUT) comes from SDL's relative motion. A window that registered for it, clipped the cursor
 *     and hid it -- what a mouse-look game does on Windows -- gets SDL's relative mouse mode.
 *   - XInput is the Xbox controllers among SDL3's gamepads (the others are input/sdl_pads.c's, as on Windows). */
#include <windows.h>
#include <SDL3/SDL.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>

#define MAXW      16
#define MAXCLASS  32
#define MAXQUEUE  64
#define RAWRING   1024

/* ==== The UI thread ============================================================================================ */
static pthread_once_t s_ui_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t s_ui_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_ui_cv = PTHREAD_COND_INITIALIZER;
static int s_ui_state;              /* 0 starting, 1 running, -1 SDL's video did not start */
static volatile DWORD s_ui_tid;

static void route_event(const SDL_Event *e);
static void apply_mouse_mode(void);
static void SDLCALL apply_mouse_mode_cb(void *unused);

static void *ui_thread(void *unused)
{
    SDL_Event e;
    extern char *program_invocation_short_name;
    (void)unused;
    s_ui_tid = GetCurrentThreadId();
    /* DXVK draws into these windows through its SDL3 surface. */
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    SDL_SetHint(SDL_HINT_APP_ID, program_invocation_short_name);
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    /* GDI drawing (StretchDIBits) goes through the window's surface. SDL's default makes that surface with an
     * accelerated renderer, which takes the window for itself (on X11 it can recreate it with SDL_WINDOW_OPENGL), and
     * DXVK's Vulkan surface on the same window is then lost: VK_ERROR_SURFACE_LOST_KHR, or no swapchain at all. The
     * native framebuffer leaves the window as it is. */
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "[WINDOW] SDL3's video did not start: %s\n", SDL_GetError());
        pthread_mutex_lock(&s_ui_mx);
        s_ui_state = -1;
        pthread_cond_broadcast(&s_ui_cv);
        pthread_mutex_unlock(&s_ui_mx);
        return NULL;
    }
    fprintf(stderr, "[WINDOW] SDL3 %d.%d.%d, video driver %s\n", SDL_VERSIONNUM_MAJOR(SDL_GetVersion()),
            SDL_VERSIONNUM_MINOR(SDL_GetVersion()), SDL_VERSIONNUM_MICRO(SDL_GetVersion()),
            SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
    pthread_mutex_lock(&s_ui_mx);
    s_ui_state = 1;
    pthread_cond_broadcast(&s_ui_cv);
    pthread_mutex_unlock(&s_ui_mx);
    for (;;) {
        /* The wait also runs the calls other threads hand to this one. */
        if (SDL_WaitEventTimeout(&e, 100)) {
            route_event(&e);
            while (SDL_PollEvent(&e)) route_event(&e);
        }
    }
    return NULL;
}

static void ui_start(void)
{
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, ui_thread, NULL) != 0) {
        s_ui_state = -1;
        return;
    }
    pthread_mutex_lock(&s_ui_mx);
    while (s_ui_state == 0) pthread_cond_wait(&s_ui_cv, &s_ui_mx);
    pthread_mutex_unlock(&s_ui_mx);
}

/* 1 when SDL's video is up (started on first use). */
int w32_ui_ensure(void)
{
    pthread_once(&s_ui_once, ui_start);
    return s_ui_state > 0;
}

static int on_ui_thread(void) { return s_ui_tid && GetCurrentThreadId() == s_ui_tid; }

static void ui_call(SDL_MainThreadCallback fn, void *arg)
{
    if (!w32_ui_ensure()) return;
    if (on_ui_thread()) fn(arg);
    else SDL_RunOnMainThread(fn, arg, true);
}

void w32_ui_call(void (*fn)(void *), void *arg) { ui_call((SDL_MainThreadCallback)fn, arg); }

/* ==== Windows and classes ====================================================================================== */
typedef struct {
    char    name[64];
    WNDPROC proc;
    UINT    style;
    HCURSOR cursor;
    int     unicode;
} WClass;

typedef struct {
    int          used;
    SDL_Window  *sdl;
    SDL_WindowID id;
    WNDPROC      proc;
    LONG_PTR     user, ctl_id;
    HINSTANCE    inst;
    HWND         parent;
    DWORD        style, ex, tid;
    int          cls;
    char         title[256];
    int          x, y, cw, ch;           /* screen position and client size, pixels */
    float        density;                /* pixels per SDL window unit */
    int          visible, minimized, maximized, fullscreen, focused, track_leave, mouse_in;
    RECT         normal;                 /* the restored rectangle (WINDOWPLACEMENT) */
    float        rel_x, rel_y, wheel, hwheel;   /* fractions carried to the next event */
    int          last_mx, last_my;
    int          accept_drop;             /* DragAcceptFiles */
} Wnd;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static WClass s_class[MAXCLASS];
static int s_nclass;
static Wnd s_w[MAXW];
static HWND s_focus, s_capture;

static Wnd *wnd_of(HWND h)    /* s_lock held */
{
    int i;
    if (!h) return NULL;
    for (i = 0; i < MAXW; i++) if (s_w[i].used && (HWND)s_w[i].sdl == h) return &s_w[i];
    return NULL;
}

static Wnd *wnd_by_id(SDL_WindowID id)    /* s_lock held */
{
    int i;
    for (i = 0; i < MAXW; i++) if (s_w[i].used && s_w[i].id == id) return &s_w[i];
    return NULL;
}

void *w32_sdl_window(HWND w)
{
    void *r;
    pthread_mutex_lock(&s_lock);
    r = wnd_of(w) ? (void *)w : NULL;
    pthread_mutex_unlock(&s_lock);
    return r;
}

static void utf8_of(LPCWSTR w, char *out, size_t size)
{
    out[0] = 0;
    if (w) WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL);
}

static int is_atom(const void *p) { return (uintptr_t)p < 0x10000; }

static ATOM register_class(const char *name, WNDPROC proc, UINT style, HCURSOR cursor, int unicode)
{
    int i;
    ATOM a = 0;
    pthread_mutex_lock(&s_lock);
    for (i = 0; i < s_nclass; i++) if (!strcasecmp(s_class[i].name, name)) break;
    if (i < s_nclass) SetLastError(1410 /* ERROR_CLASS_ALREADY_EXISTS */);
    else if (s_nclass < MAXCLASS) {
        WClass *c = &s_class[s_nclass++];
        snprintf(c->name, sizeof c->name, "%s", name);
        c->proc = proc; c->style = style; c->cursor = cursor; c->unicode = unicode;
        a = (ATOM)(0xC000 + i);
    }
    pthread_mutex_unlock(&s_lock);
    return a;
}

ATOM RegisterClassA(const WNDCLASSA *c)
{
    if (!c || !c->lpszClassName || is_atom(c->lpszClassName)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    return register_class(c->lpszClassName, c->lpfnWndProc, c->style, c->hCursor, 0);
}
ATOM RegisterClassW(const WNDCLASSW *c)
{
    char n[64];
    if (!c || !c->lpszClassName || is_atom(c->lpszClassName)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    utf8_of(c->lpszClassName, n, sizeof n);
    return register_class(n, c->lpfnWndProc, c->style, c->hCursor, 1);
}
ATOM RegisterClassExA(const WNDCLASSEXA *c)
{
    if (!c || !c->lpszClassName || is_atom(c->lpszClassName)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    return register_class(c->lpszClassName, c->lpfnWndProc, c->style, c->hCursor, 0);
}
ATOM RegisterClassExW(const WNDCLASSEXW *c)
{
    char n[64];
    if (!c || !c->lpszClassName || is_atom(c->lpszClassName)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    utf8_of(c->lpszClassName, n, sizeof n);
    return register_class(n, c->lpfnWndProc, c->style, c->hCursor, 1);
}
BOOL UnregisterClassA(LPCSTR name, HINSTANCE inst) { (void)name; (void)inst; return TRUE; }
BOOL UnregisterClassW(LPCWSTR name, HINSTANCE inst) { (void)name; (void)inst; return TRUE; }

static int find_class(const char *name)   /* s_lock held */
{
    int i;
    for (i = 0; i < s_nclass; i++) if (!strcasecmp(s_class[i].name, name)) return i;
    return -1;
}

/* ==== Message queues =========================================================================================== */
typedef struct {
    DWORD tid;
    MSG *buf;
    size_t cap, head, count;
    pthread_mutex_t mx;
    pthread_cond_t cv;
    int quit, quit_code;
    LONG last_time;
} Queue;

static pthread_mutex_t s_q_lock = PTHREAD_MUTEX_INITIALIZER;
static Queue *s_q[MAXQUEUE];
static __thread Queue *t_q;

static Queue *queue_for(DWORD tid)
{
    int i;
    Queue *q = NULL;
    pthread_mutex_lock(&s_q_lock);
    for (i = 0; i < MAXQUEUE; i++) if (s_q[i] && s_q[i]->tid == tid) { q = s_q[i]; break; }
    if (!q) {
        for (i = 0; i < MAXQUEUE && s_q[i]; i++) {}
        if (i < MAXQUEUE) {
            pthread_condattr_t ca;
            q = (Queue *)calloc(1, sizeof *q);
            q->tid = tid;
            q->cap = 1024;
            q->buf = (MSG *)calloc(q->cap, sizeof(MSG));
            pthread_mutex_init(&q->mx, NULL);
            pthread_condattr_init(&ca);
            pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
            pthread_cond_init(&q->cv, &ca);
            s_q[i] = q;
        }
    }
    pthread_mutex_unlock(&s_q_lock);
    return q;
}

static Queue *my_queue(void)
{
    if (!t_q) t_q = queue_for(GetCurrentThreadId());
    return t_q;
}

static DWORD msg_time(void) { return GetTickCount(); }

static void queue_post(Queue *q, HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    MSG msg;
    if (!q) return;
    msg.hwnd = h; msg.message = m; msg.wParam = wp; msg.lParam = lp; msg.time = msg_time();
    msg.pt.x = msg.pt.y = 0;
    pthread_mutex_lock(&q->mx);
    if (q->count == q->cap) {   /* grow, keeping order */
        size_t i, nc = q->cap * 2;
        MSG *nb = (MSG *)malloc(nc * sizeof(MSG));
        if (!nb) { pthread_mutex_unlock(&q->mx); return; }
        for (i = 0; i < q->count; i++) nb[i] = q->buf[(q->head + i) % q->cap];
        free(q->buf);
        q->buf = nb; q->cap = nc; q->head = 0;
    }
    q->buf[(q->head + q->count) % q->cap] = msg;
    q->count++;
    pthread_cond_broadcast(&q->cv);
    pthread_mutex_unlock(&q->mx);
}

static int msg_matches(const MSG *m, HWND w, UINT min, UINT max)
{
    if (w == (HWND)-1) { if (m->hwnd) return 0; }
    else if (w && m->hwnd != w) return 0;
    if (min || max) return m->message >= min && m->message <= max;
    return 1;
}

/* q->mx held. 1 when a message was found (and removed when asked). */
static int queue_take(Queue *q, MSG *out, HWND w, UINT min, UINT max, int remove)
{
    size_t i;
    for (i = 0; i < q->count; i++) {
        MSG *m = &q->buf[(q->head + i) % q->cap];
        if (!msg_matches(m, w, min, max)) continue;
        if (out) *out = *m;
        if (remove) {
            size_t j;
            for (j = i; j > 0; j--) q->buf[(q->head + j) % q->cap] = q->buf[(q->head + j - 1) % q->cap];
            q->head = (q->head + 1) % q->cap;
            q->count--;
        }
        q->last_time = (LONG)(out ? out->time : 0);
        return 1;
    }
    if (q->quit && (!min || (WM_QUIT >= min && WM_QUIT <= max))) {
        if (out) { memset(out, 0, sizeof *out); out->message = WM_QUIT; out->wParam = (WPARAM)q->quit_code; out->time = msg_time(); }
        if (remove) q->quit = 0;
        return 1;
    }
    return 0;
}

static void cursor_of(MSG *m)
{
    POINT p;
    GetCursorPos(&p);
    m->pt = p;
}

BOOL PeekMessageA(LPMSG m, HWND w, UINT min, UINT max, UINT flags)
{
    Queue *q = my_queue();
    int r;
    if (!q) return FALSE;
    pthread_mutex_lock(&q->mx);
    r = queue_take(q, m, w, min, max, (flags & PM_REMOVE) != 0);
    pthread_mutex_unlock(&q->mx);
    if (r && m) cursor_of(m);
    return r ? TRUE : FALSE;
}
BOOL PeekMessageW(LPMSG m, HWND w, UINT min, UINT max, UINT flags) { return PeekMessageA(m, w, min, max, flags); }

BOOL GetMessageA(LPMSG m, HWND w, UINT min, UINT max)
{
    Queue *q = my_queue();
    if (!q || !m) return -1;
    pthread_mutex_lock(&q->mx);
    while (!queue_take(q, m, w, min, max, 1)) pthread_cond_wait(&q->cv, &q->mx);
    pthread_mutex_unlock(&q->mx);
    cursor_of(m);
    return m->message == WM_QUIT ? FALSE : TRUE;
}
BOOL GetMessageW(LPMSG m, HWND w, UINT min, UINT max) { return GetMessageA(m, w, min, max); }

BOOL WaitMessage(void)
{
    Queue *q = my_queue();
    if (!q) return FALSE;
    pthread_mutex_lock(&q->mx);
    while (!q->count && !q->quit) pthread_cond_wait(&q->cv, &q->mx);
    pthread_mutex_unlock(&q->mx);
    return TRUE;
}

static void abs_deadline(struct timespec *ts, DWORD ms)
{
    clock_gettime(CLOCK_MONOTONIC, ts);
    ts->tv_sec += ms / 1000;
    ts->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) { ts->tv_sec++; ts->tv_nsec -= 1000000000L; }
}

DWORD MsgWaitForMultipleObjectsEx(DWORD n, const HANDLE *h, DWORD ms, DWORD wake, DWORD flags)
{
    Queue *q = my_queue();
    DWORD start = GetTickCount();
    (void)wake;
    for (;;) {
        DWORD now, left, slice;
        if (n) {
            DWORD r = WaitForMultipleObjects(n, h, (flags & 1 /* MWMO_WAITALL */) != 0, 0);
            if (r != WAIT_TIMEOUT) return r;
        }
        if (q) {
            pthread_mutex_lock(&q->mx);
            if (q->count || q->quit) { pthread_mutex_unlock(&q->mx); return WAIT_OBJECT_0 + n; }
            pthread_mutex_unlock(&q->mx);
        }
        now = GetTickCount();
        if (ms != INFINITE && now - start >= ms) return WAIT_TIMEOUT;
        left = ms == INFINITE ? 1000 : ms - (now - start);
        /* With objects to watch as well, look at them again after a millisecond. */
        slice = n ? (left < 1 ? left : 1) : left;
        if (q) {
            struct timespec ts;
            abs_deadline(&ts, slice);
            pthread_mutex_lock(&q->mx);
            if (!q->count && !q->quit) pthread_cond_timedwait(&q->cv, &q->mx, &ts);
            pthread_mutex_unlock(&q->mx);
        } else Sleep(slice);
    }
}

DWORD MsgWaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD wake)
{
    return MsgWaitForMultipleObjectsEx(n, h, ms, wake, all ? 1 : 0);
}

LONG GetMessageTime(void) { Queue *q = my_queue(); return q ? q->last_time : 0; }
LPARAM GetMessageExtraInfo(void) { return 0; }

static Queue *owner_queue(HWND h)
{
    DWORD tid = 0;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) tid = w->tid; }
    pthread_mutex_unlock(&s_lock);
    return tid ? queue_for(tid) : NULL;
}

BOOL PostMessageA(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    Queue *q = h ? owner_queue(h) : my_queue();
    if (!q) { SetLastError(1400 /* ERROR_INVALID_WINDOW_HANDLE */); return FALSE; }
    queue_post(q, h, m, wp, lp);
    return TRUE;
}
BOOL PostMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp) { return PostMessageA(h, m, wp, lp); }

BOOL PostThreadMessageA(DWORD tid, UINT m, WPARAM wp, LPARAM lp)
{
    Queue *q = queue_for(tid);
    if (!q) return FALSE;
    queue_post(q, NULL, m, wp, lp);
    return TRUE;
}
BOOL PostThreadMessageW(DWORD tid, UINT m, WPARAM wp, LPARAM lp) { return PostThreadMessageA(tid, m, wp, lp); }

VOID PostQuitMessage(int code)
{
    Queue *q = my_queue();
    if (!q) return;
    pthread_mutex_lock(&q->mx);
    q->quit = 1; q->quit_code = code;
    pthread_cond_broadcast(&q->cv);
    pthread_mutex_unlock(&q->mx);
}

static WNDPROC proc_of(HWND h)
{
    WNDPROC p = NULL;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) p = w->proc; }
    pthread_mutex_unlock(&s_lock);
    return p;
}

LRESULT SendMessageA(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    /* The procedure runs on the calling thread: no window here is ever sent a message across threads by the code
     * this layer serves, and SDL's events arrive posted. */
    WNDPROC p = proc_of(h);
    return p ? p(h, m, wp, lp) : 0;
}
LRESULT SendMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp) { return SendMessageA(h, m, wp, lp); }

LRESULT DispatchMessageA(const MSG *m)
{
    WNDPROC p;
    if (!m || !m->hwnd) return 0;
    p = proc_of(m->hwnd);
    return p ? p(m->hwnd, m->message, m->wParam, m->lParam) : 0;
}
LRESULT DispatchMessageW(const MSG *m) { return DispatchMessageA(m); }

LRESULT CallWindowProcA(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp) { return p ? p(w, m, wp, lp) : 0; }
LRESULT CallWindowProcW(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp) { return p ? p(w, m, wp, lp) : 0; }

/* ==== Keyboard ================================================================================================= */
/* SDL scancode -> the PC's set-1 scan code (with 0x100 for the E0 prefix) and the US-layout virtual key. */
typedef struct { SDL_Scancode sc; WORD scan; BYTE vk; } KeyMap;
static const KeyMap s_keys[] = {
    { SDL_SCANCODE_A, 0x1E, 'A' }, { SDL_SCANCODE_B, 0x30, 'B' }, { SDL_SCANCODE_C, 0x2E, 'C' },
    { SDL_SCANCODE_D, 0x20, 'D' }, { SDL_SCANCODE_E, 0x12, 'E' }, { SDL_SCANCODE_F, 0x21, 'F' },
    { SDL_SCANCODE_G, 0x22, 'G' }, { SDL_SCANCODE_H, 0x23, 'H' }, { SDL_SCANCODE_I, 0x17, 'I' },
    { SDL_SCANCODE_J, 0x24, 'J' }, { SDL_SCANCODE_K, 0x25, 'K' }, { SDL_SCANCODE_L, 0x26, 'L' },
    { SDL_SCANCODE_M, 0x32, 'M' }, { SDL_SCANCODE_N, 0x31, 'N' }, { SDL_SCANCODE_O, 0x18, 'O' },
    { SDL_SCANCODE_P, 0x19, 'P' }, { SDL_SCANCODE_Q, 0x10, 'Q' }, { SDL_SCANCODE_R, 0x13, 'R' },
    { SDL_SCANCODE_S, 0x1F, 'S' }, { SDL_SCANCODE_T, 0x14, 'T' }, { SDL_SCANCODE_U, 0x16, 'U' },
    { SDL_SCANCODE_V, 0x2F, 'V' }, { SDL_SCANCODE_W, 0x11, 'W' }, { SDL_SCANCODE_X, 0x2D, 'X' },
    { SDL_SCANCODE_Y, 0x15, 'Y' }, { SDL_SCANCODE_Z, 0x2C, 'Z' },
    { SDL_SCANCODE_1, 0x02, '1' }, { SDL_SCANCODE_2, 0x03, '2' }, { SDL_SCANCODE_3, 0x04, '3' },
    { SDL_SCANCODE_4, 0x05, '4' }, { SDL_SCANCODE_5, 0x06, '5' }, { SDL_SCANCODE_6, 0x07, '6' },
    { SDL_SCANCODE_7, 0x08, '7' }, { SDL_SCANCODE_8, 0x09, '8' }, { SDL_SCANCODE_9, 0x0A, '9' },
    { SDL_SCANCODE_0, 0x0B, '0' },
    { SDL_SCANCODE_RETURN, 0x1C, VK_RETURN }, { SDL_SCANCODE_ESCAPE, 0x01, VK_ESCAPE },
    { SDL_SCANCODE_BACKSPACE, 0x0E, VK_BACK }, { SDL_SCANCODE_TAB, 0x0F, VK_TAB },
    { SDL_SCANCODE_SPACE, 0x39, VK_SPACE }, { SDL_SCANCODE_MINUS, 0x0C, VK_OEM_MINUS },
    { SDL_SCANCODE_EQUALS, 0x0D, VK_OEM_PLUS }, { SDL_SCANCODE_LEFTBRACKET, 0x1A, VK_OEM_4 },
    { SDL_SCANCODE_RIGHTBRACKET, 0x1B, VK_OEM_6 }, { SDL_SCANCODE_BACKSLASH, 0x2B, VK_OEM_5 },
    { SDL_SCANCODE_NONUSHASH, 0x2B, VK_OEM_5 }, { SDL_SCANCODE_SEMICOLON, 0x27, VK_OEM_1 },
    { SDL_SCANCODE_APOSTROPHE, 0x28, VK_OEM_7 }, { SDL_SCANCODE_GRAVE, 0x29, VK_OEM_3 },
    { SDL_SCANCODE_COMMA, 0x33, VK_OEM_COMMA }, { SDL_SCANCODE_PERIOD, 0x34, VK_OEM_PERIOD },
    { SDL_SCANCODE_SLASH, 0x35, VK_OEM_2 }, { SDL_SCANCODE_CAPSLOCK, 0x3A, VK_CAPITAL },
    { SDL_SCANCODE_F1, 0x3B, VK_F1 }, { SDL_SCANCODE_F2, 0x3C, VK_F2 }, { SDL_SCANCODE_F3, 0x3D, VK_F3 },
    { SDL_SCANCODE_F4, 0x3E, VK_F4 }, { SDL_SCANCODE_F5, 0x3F, VK_F5 }, { SDL_SCANCODE_F6, 0x40, VK_F6 },
    { SDL_SCANCODE_F7, 0x41, VK_F7 }, { SDL_SCANCODE_F8, 0x42, VK_F8 }, { SDL_SCANCODE_F9, 0x43, VK_F9 },
    { SDL_SCANCODE_F10, 0x44, VK_F10 }, { SDL_SCANCODE_F11, 0x57, VK_F11 }, { SDL_SCANCODE_F12, 0x58, VK_F12 },
    { SDL_SCANCODE_F13, 0x64, VK_F13 }, { SDL_SCANCODE_F14, 0x65, VK_F14 }, { SDL_SCANCODE_F15, 0x66, VK_F15 },
    { SDL_SCANCODE_F16, 0x67, VK_F16 }, { SDL_SCANCODE_F17, 0x68, VK_F17 }, { SDL_SCANCODE_F18, 0x69, VK_F18 },
    { SDL_SCANCODE_F19, 0x6A, VK_F19 }, { SDL_SCANCODE_F20, 0x6B, VK_F20 }, { SDL_SCANCODE_F21, 0x6C, VK_F21 },
    { SDL_SCANCODE_F22, 0x6D, VK_F22 }, { SDL_SCANCODE_F23, 0x6E, VK_F23 }, { SDL_SCANCODE_F24, 0x76, VK_F24 },
    { SDL_SCANCODE_PRINTSCREEN, 0x137, VK_SNAPSHOT }, { SDL_SCANCODE_SCROLLLOCK, 0x46, VK_SCROLL },
    { SDL_SCANCODE_PAUSE, 0x45, VK_PAUSE }, { SDL_SCANCODE_INSERT, 0x152, VK_INSERT },
    { SDL_SCANCODE_HOME, 0x147, VK_HOME }, { SDL_SCANCODE_PAGEUP, 0x149, VK_PRIOR },
    { SDL_SCANCODE_DELETE, 0x153, VK_DELETE }, { SDL_SCANCODE_END, 0x14F, VK_END },
    { SDL_SCANCODE_PAGEDOWN, 0x151, VK_NEXT }, { SDL_SCANCODE_RIGHT, 0x14D, VK_RIGHT },
    { SDL_SCANCODE_LEFT, 0x14B, VK_LEFT }, { SDL_SCANCODE_DOWN, 0x150, VK_DOWN }, { SDL_SCANCODE_UP, 0x148, VK_UP },
    { SDL_SCANCODE_NUMLOCKCLEAR, 0x145, VK_NUMLOCK }, { SDL_SCANCODE_KP_DIVIDE, 0x135, VK_DIVIDE },
    { SDL_SCANCODE_KP_MULTIPLY, 0x37, VK_MULTIPLY }, { SDL_SCANCODE_KP_MINUS, 0x4A, VK_SUBTRACT },
    { SDL_SCANCODE_KP_PLUS, 0x4E, VK_ADD }, { SDL_SCANCODE_KP_ENTER, 0x11C, VK_RETURN },
    { SDL_SCANCODE_KP_1, 0x4F, VK_NUMPAD1 }, { SDL_SCANCODE_KP_2, 0x50, VK_NUMPAD2 },
    { SDL_SCANCODE_KP_3, 0x51, VK_NUMPAD3 }, { SDL_SCANCODE_KP_4, 0x4B, VK_NUMPAD4 },
    { SDL_SCANCODE_KP_5, 0x4C, VK_NUMPAD5 }, { SDL_SCANCODE_KP_6, 0x4D, VK_NUMPAD6 },
    { SDL_SCANCODE_KP_7, 0x47, VK_NUMPAD7 }, { SDL_SCANCODE_KP_8, 0x48, VK_NUMPAD8 },
    { SDL_SCANCODE_KP_9, 0x49, VK_NUMPAD9 }, { SDL_SCANCODE_KP_0, 0x52, VK_NUMPAD0 },
    { SDL_SCANCODE_KP_PERIOD, 0x53, VK_DECIMAL }, { SDL_SCANCODE_NONUSBACKSLASH, 0x56, VK_OEM_102 },
    { SDL_SCANCODE_APPLICATION, 0x15D, VK_APPS }, { SDL_SCANCODE_LCTRL, 0x1D, VK_LCONTROL },
    { SDL_SCANCODE_LSHIFT, 0x2A, VK_LSHIFT }, { SDL_SCANCODE_LALT, 0x38, VK_LMENU },
    { SDL_SCANCODE_LGUI, 0x15B, VK_LWIN }, { SDL_SCANCODE_RCTRL, 0x11D, VK_RCONTROL },
    { SDL_SCANCODE_RSHIFT, 0x36, VK_RSHIFT }, { SDL_SCANCODE_RALT, 0x138, VK_RMENU },
    { SDL_SCANCODE_RGUI, 0x15C, VK_RWIN }, { SDL_SCANCODE_MUTE, 0x120, VK_VOLUME_MUTE },
    { SDL_SCANCODE_VOLUMEUP, 0x130, VK_VOLUME_UP }, { SDL_SCANCODE_VOLUMEDOWN, 0x12E, VK_VOLUME_DOWN },
    { SDL_SCANCODE_MEDIA_NEXT_TRACK, 0x119, VK_MEDIA_NEXT_TRACK },
    { SDL_SCANCODE_MEDIA_PREVIOUS_TRACK, 0x110, VK_MEDIA_PREV_TRACK },
    { SDL_SCANCODE_MEDIA_STOP, 0x124, VK_MEDIA_STOP }, { SDL_SCANCODE_MEDIA_PLAY_PAUSE, 0x122, VK_MEDIA_PLAY_PAUSE },
    { SDL_SCANCODE_AC_BACK, 0x16A, VK_BROWSER_BACK }, { SDL_SCANCODE_AC_FORWARD, 0x169, VK_BROWSER_FORWARD },
};
#define NKEYS ((int)(sizeof s_keys / sizeof s_keys[0]))

static const KeyMap *key_by_sc(SDL_Scancode sc)
{
    int i;
    for (i = 0; i < NKEYS; i++) if (s_keys[i].sc == sc) return &s_keys[i];
    return NULL;
}

static const KeyMap *key_by_scan(UINT scan)
{
    int i;
    for (i = 0; i < NKEYS; i++) if (s_keys[i].scan == scan) return &s_keys[i];
    return NULL;
}

/* The numeric keypad with Num Lock off sends the cursor keys, as on Windows. */
static BYTE numpad_nav(BYTE vk)
{
    switch (vk) {
    case VK_NUMPAD0: return VK_INSERT; case VK_NUMPAD1: return VK_END; case VK_NUMPAD2: return VK_DOWN;
    case VK_NUMPAD3: return VK_NEXT; case VK_NUMPAD4: return VK_LEFT; case VK_NUMPAD5: return VK_CLEAR;
    case VK_NUMPAD6: return VK_RIGHT; case VK_NUMPAD7: return VK_HOME; case VK_NUMPAD8: return VK_UP;
    case VK_NUMPAD9: return VK_PRIOR; case VK_DECIMAL: return VK_DELETE;
    }
    return vk;
}

/* The virtual key of a key: letters and digits follow the keyboard layout, as Windows' do. */
static BYTE vk_of(SDL_Scancode sc, SDL_Keycode key, SDL_Keymod mod)
{
    const KeyMap *k = key_by_sc(sc);
    BYTE vk = k ? k->vk : 0;
    if (key >= 'a' && key <= 'z') return (BYTE)(key - 'a' + 'A');
    if (key >= '0' && key <= '9' && vk >= '0' && vk <= '9') return (BYTE)key;
    if (vk >= VK_NUMPAD0 && vk <= VK_DECIMAL && vk != VK_MULTIPLY && vk != VK_ADD && vk != VK_SUBTRACT &&
        vk != VK_SEPARATOR && !(mod & SDL_KMOD_NUM)) return numpad_nav(vk);
    return vk;
}

/* Key state, as GetAsyncKeyState reports it: bit 0x80 down, bit 0x01 toggled. */
static volatile BYTE s_keystate[256];

static void key_set(int vk, int down)
{
    if (vk <= 0 || vk > 255) return;
    if (down) {
        if (!(s_keystate[vk] & 0x80)) s_keystate[vk] ^= 0x01;
        s_keystate[vk] |= 0x80;
    } else s_keystate[vk] &= (BYTE)~0x80;
}

static void key_update_generic(void)
{
    key_set(VK_SHIFT, (s_keystate[VK_LSHIFT] | s_keystate[VK_RSHIFT]) & 0x80);
    key_set(VK_CONTROL, (s_keystate[VK_LCONTROL] | s_keystate[VK_RCONTROL]) & 0x80);
    key_set(VK_MENU, (s_keystate[VK_LMENU] | s_keystate[VK_RMENU]) & 0x80);
}

SHORT GetAsyncKeyState(int vk)
{
    if (vk <= 0 || vk > 255) return 0;
    return (s_keystate[vk] & 0x80) ? (SHORT)0x8000 : 0;
}

SHORT GetKeyState(int vk)
{
    BYTE s;
    if (vk <= 0 || vk > 255) return 0;
    s = s_keystate[vk];
    return (SHORT)(((s & 0x80) ? 0xFF80 : 0) | (s & 0x01));
}

BOOL GetKeyboardState(PBYTE keys)
{
    int i;
    if (!keys) return FALSE;
    for (i = 0; i < 256; i++) keys[i] = s_keystate[i];
    return TRUE;
}

UINT MapVirtualKeyExW(UINT code, UINT type, HKL layout)
{
    int i;
    (void)layout;
    switch (type) {
    case MAPVK_VK_TO_VSC:
    case MAPVK_VK_TO_VSC_EX:
        if (code == VK_SHIFT) code = VK_LSHIFT;
        if (code == VK_CONTROL) code = VK_LCONTROL;
        if (code == VK_MENU) code = VK_LMENU;
        for (i = 0; i < NKEYS; i++) {
            if (s_keys[i].vk != code) continue;
            if (type == MAPVK_VK_TO_VSC) return s_keys[i].scan & 0xFF;
            return (s_keys[i].scan & 0x100) ? (0xE000 | (s_keys[i].scan & 0xFF)) : s_keys[i].scan;
        }
        if (code >= 'A' && code <= 'Z') {
            SDL_Scancode sc = SDL_GetScancodeFromKey((SDL_Keycode)(code - 'A' + 'a'), NULL);
            const KeyMap *k = key_by_sc(sc);
            return k ? k->scan & 0xFF : 0;
        }
        return 0;
    case MAPVK_VSC_TO_VK:
    case MAPVK_VSC_TO_VK_EX: {
        UINT scan = (code & 0xFF) | (((code & 0xFF00) == 0xE000) ? 0x100 : 0);
        const KeyMap *k = key_by_scan(scan);
        BYTE vk;
        if (!k) return 0;
        vk = vk_of(k->sc, SDL_GetKeyFromScancode(k->sc, SDL_KMOD_NONE, false), SDL_KMOD_NUM);
        if (type == MAPVK_VSC_TO_VK) {
            if (vk == VK_LSHIFT || vk == VK_RSHIFT) return VK_SHIFT;
            if (vk == VK_LCONTROL || vk == VK_RCONTROL) return VK_CONTROL;
            if (vk == VK_LMENU || vk == VK_RMENU) return VK_MENU;
        }
        return vk;
    }
    case MAPVK_VK_TO_CHAR:
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) return code;
        switch (code) {
        case VK_SPACE: return ' '; case VK_OEM_MINUS: return '-'; case VK_OEM_PLUS: return '=';
        case VK_OEM_4: return '['; case VK_OEM_6: return ']'; case VK_OEM_5: return '\\';
        case VK_OEM_1: return ';'; case VK_OEM_7: return '\''; case VK_OEM_3: return '`';
        case VK_OEM_COMMA: return ','; case VK_OEM_PERIOD: return '.'; case VK_OEM_2: return '/';
        case VK_MULTIPLY: return '*'; case VK_ADD: return '+'; case VK_SUBTRACT: return '-';
        case VK_DECIMAL: return '.'; case VK_DIVIDE: return '/';
        }
        if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) return '0' + (code - VK_NUMPAD0);
        return 0;
    }
    return 0;
}
UINT MapVirtualKeyExA(UINT code, UINT type, HKL layout) { return MapVirtualKeyExW(code, type, layout); }
UINT MapVirtualKeyA(UINT code, UINT type) { return MapVirtualKeyExW(code, type, NULL); }
UINT MapVirtualKeyW(UINT code, UINT type) { return MapVirtualKeyExW(code, type, NULL); }

int GetKeyNameTextA(LONG lparam, LPSTR out, int size)
{
    UINT scan = ((UINT)lparam >> 16) & 0xFF;
    const KeyMap *k = key_by_scan(scan | ((lparam & (1L << 24)) ? 0x100 : 0));
    const char *name = NULL;
    if (!out || size <= 0) return 0;
    if (!k) k = key_by_scan(scan);
    if (k) {
        SDL_Keycode key = SDL_GetKeyFromScancode(k->sc, SDL_KMOD_NONE, false);
        name = SDL_GetKeyName(key);
        if (!name || !*name) name = SDL_GetScancodeName(k->sc);
    }
    if (!name) name = "";
    snprintf(out, (size_t)size, "%s", name);
    return (int)strlen(out);
}

int GetKeyNameTextW(LONG lparam, LPWSTR out, int size)
{
    char a[128];
    int n;
    if (!out || size <= 0) return 0;
    GetKeyNameTextA(lparam, a, sizeof a);
    n = MultiByteToWideChar(CP_UTF8, 0, a, -1, out, size);
    return n > 0 ? n - 1 : 0;
}

HKL GetKeyboardLayout(DWORD tid) { (void)tid; return (HKL)(uintptr_t)0x04090409; }

int ToUnicode(UINT vk, UINT scan, const BYTE *state, LPWSTR out, int size, UINT flags)
{
    UINT c = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR);
    (void)scan; (void)flags;
    if (!c || !out || size < 1) return 0;
    if (c >= 'A' && c <= 'Z' && !(state && (state[VK_SHIFT] & 0x80)) == !(state && (state[VK_CAPITAL] & 1)))
        c = c - 'A' + 'a';
    out[0] = (WCHAR)c;
    return 1;
}

SHORT VkKeyScanW(WCHAR c)
{
    if (c >= 'a' && c <= 'z') return (SHORT)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return (SHORT)(0x100 | c);
    if (c >= '0' && c <= '9') return (SHORT)c;
    if (c == ' ') return VK_SPACE;
    return -1;
}

UINT SendInput(UINT n, LPINPUT in, int size) { (void)n; (void)in; (void)size; return 0; }

/* Control characters Windows' TranslateMessage makes from keys (the printable ones come from SDL's text input). */
BOOL TranslateMessage(const MSG *m)
{
    WCHAR c = 0;
    if (!m || m->message != WM_KEYDOWN) return FALSE;
    switch (m->wParam) {
    case VK_RETURN: c = '\r'; break;
    case VK_BACK:   c = '\b'; break;
    case VK_TAB:    c = '\t'; break;
    case VK_ESCAPE: c = 0x1B; break;
    default:
        if ((s_keystate[VK_CONTROL] & 0x80) && !(s_keystate[VK_MENU] & 0x80) &&
            m->wParam >= 'A' && m->wParam <= 'Z') c = (WCHAR)(m->wParam - 'A' + 1);
    }
    if (!c) return FALSE;
    PostMessageA(m->hwnd, WM_CHAR, c, m->lParam & 0x00FF0000);
    return TRUE;
}

/* ==== Raw input ================================================================================================ */
static RAWINPUT s_raw[RAWRING];
static uint32_t s_raw_seq_of[RAWRING];
static uint32_t s_raw_seq;
static int s_raw_mouse;
static HWND s_raw_target;

BOOL RegisterRawInputDevices(PCRAWINPUTDEVICE d, UINT n, UINT size)
{
    UINT i;
    (void)size;
    if (!d) return FALSE;
    for (i = 0; i < n; i++) {
        if (d[i].usUsagePage != 1 || d[i].usUsage != 2) continue;   /* the mouse; the keyboard comes as messages */
        pthread_mutex_lock(&s_lock);
        s_raw_mouse = !(d[i].dwFlags & RIDEV_REMOVE);
        s_raw_target = s_raw_mouse ? d[i].hwndTarget : NULL;
        pthread_mutex_unlock(&s_lock);
    }
    ui_call(apply_mouse_mode_cb, NULL);
    return TRUE;
}

static HRAWINPUT raw_store(const RAWINPUT *r)    /* s_lock held */
{
    uint32_t seq = ++s_raw_seq;
    if (!seq) seq = ++s_raw_seq;
    s_raw[seq % RAWRING] = *r;
    s_raw_seq_of[seq % RAWRING] = seq;
    return (HRAWINPUT)(uintptr_t)seq;
}

UINT GetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT header_size)
{
    uint32_t seq = (uint32_t)(uintptr_t)h;
    UINT need = cmd == RID_HEADER ? (UINT)sizeof(RAWINPUTHEADER) : (UINT)sizeof(RAWINPUT);
    (void)header_size;
    if (!size) return (UINT)-1;
    if (!data) { *size = need; return 0; }
    if (*size < need) { *size = need; SetLastError(ERROR_INSUFFICIENT_BUFFER); return (UINT)-1; }
    pthread_mutex_lock(&s_lock);
    if (s_raw_seq_of[seq % RAWRING] != seq) { pthread_mutex_unlock(&s_lock); SetLastError(ERROR_INVALID_HANDLE); return (UINT)-1; }
    memcpy(data, &s_raw[seq % RAWRING], need);
    pthread_mutex_unlock(&s_lock);
    return need;
}

/* ==== The cursor =============================================================================================== */
static HCURSOR s_cursor = (HCURSOR)IDC_ARROW;
static int s_show_count;
static RECT s_clip;
static int s_clip_on;
static SDL_Cursor *s_sdl_cursor[16];
static int s_relative;

static SDL_SystemCursor sys_cursor(HCURSOR c)
{
    switch ((uintptr_t)c) {
    case 32513: return SDL_SYSTEM_CURSOR_TEXT;
    case 32514: return SDL_SYSTEM_CURSOR_WAIT;
    case 32515: return SDL_SYSTEM_CURSOR_CROSSHAIR;
    case 32642: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case 32643: return SDL_SYSTEM_CURSOR_NESW_RESIZE;
    case 32644: return SDL_SYSTEM_CURSOR_EW_RESIZE;
    case 32645: return SDL_SYSTEM_CURSOR_NS_RESIZE;
    case 32646: return SDL_SYSTEM_CURSOR_MOVE;
    case 32648: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    case 32649: return SDL_SYSTEM_CURSOR_POINTER;
    case 32650: return SDL_SYSTEM_CURSOR_PROGRESS;
    }
    return SDL_SYSTEM_CURSOR_DEFAULT;
}

/* UI thread: the cursor's look, and how the mouse is held, from what the Windows code asked for. */
static void apply_mouse_mode(void)
{
    int i, hidden, rel;
    HWND target;
    RECT clip;
    int clip_on;
    HCURSOR cur;

    pthread_mutex_lock(&s_lock);
    cur = s_cursor;
    hidden = !cur || s_show_count < 0;
    target = s_capture ? s_capture : s_focus;
    clip_on = s_clip_on;
    clip = s_clip;
    /* Raw mouse input, a clipped cursor and no cursor shown: mouse look. SDL's relative mode gives the same
     * unbounded motion and keeps the pointer in the window on every desktop. */
    rel = s_raw_mouse && clip_on && hidden && target && wnd_of(target) && wnd_of(target)->focused;
    for (i = 0; i < MAXW; i++) {
        Wnd *w = &s_w[i];
        if (!w->used) continue;
        if (rel && (HWND)w->sdl == target) continue;
        if (SDL_GetWindowRelativeMouseMode(w->sdl)) SDL_SetWindowRelativeMouseMode(w->sdl, false);
        if (clip_on && (HWND)w->sdl == target && w->density > 0) {
            SDL_Rect r;
            r.x = (int)((clip.left - w->x) / w->density);
            r.y = (int)((clip.top - w->y) / w->density);
            r.w = (int)((clip.right - clip.left) / w->density);
            r.h = (int)((clip.bottom - clip.top) / w->density);
            SDL_SetWindowMouseRect(w->sdl, &r);
        } else SDL_SetWindowMouseRect(w->sdl, NULL);
    }
    if (rel) {
        Wnd *w = wnd_of(target);
        SDL_SetWindowMouseRect(w->sdl, NULL);
        if (!SDL_GetWindowRelativeMouseMode(w->sdl)) SDL_SetWindowRelativeMouseMode(w->sdl, true);
    }
    s_relative = rel;
    pthread_mutex_unlock(&s_lock);

    if (hidden) SDL_HideCursor();
    else {
        SDL_SystemCursor sc = sys_cursor(cur);
        if ((int)sc < 16 && !s_sdl_cursor[sc]) s_sdl_cursor[sc] = SDL_CreateSystemCursor(sc);
        if ((int)sc < 16 && s_sdl_cursor[sc]) SDL_SetCursor(s_sdl_cursor[sc]);
        SDL_ShowCursor();
    }
}

static void SDLCALL apply_mouse_mode_cb(void *unused) { (void)unused; apply_mouse_mode(); }

HCURSOR LoadCursorA(HINSTANCE inst, LPCSTR name)
{
    (void)inst;
    return (HCURSOR)(is_atom(name) ? (uintptr_t)name : 32512);
}
HCURSOR LoadCursorW(HINSTANCE inst, LPCWSTR name) { (void)inst; return (HCURSOR)(is_atom(name) ? (uintptr_t)name : 32512); }

HANDLE LoadImageW(HINSTANCE inst, LPCWSTR name, UINT type, int cx, int cy, UINT flags)
{
    (void)cx; (void)cy; (void)flags;
    if (type == IMAGE_ICON) return (HANDLE)LoadIconW(inst, name);      /* (the desktop file names the icon) */
    if (type == IMAGE_CURSOR) return (HANDLE)LoadCursorW(inst, name);
    SetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}
HICON LoadIconA(HINSTANCE inst, LPCSTR name) { (void)inst; (void)name; return (HICON)(uintptr_t)1; }
HICON LoadIconW(HINSTANCE inst, LPCWSTR name) { (void)inst; (void)name; return (HICON)(uintptr_t)1; }

HCURSOR SetCursor(HCURSOR c)
{
    HCURSOR old;
    pthread_mutex_lock(&s_lock);
    old = s_cursor;
    s_cursor = c;
    pthread_mutex_unlock(&s_lock);
    if (old != c) ui_call(apply_mouse_mode_cb, NULL);
    return old;
}

HCURSOR GetCursor(void) { return s_cursor; }

int ShowCursor(BOOL show)
{
    int n, was_hidden;
    pthread_mutex_lock(&s_lock);
    was_hidden = s_show_count < 0;
    n = show ? ++s_show_count : --s_show_count;
    pthread_mutex_unlock(&s_lock);
    if (was_hidden != (n < 0)) ui_call(apply_mouse_mode_cb, NULL);
    return n;
}

static int s_mouse_x, s_mouse_y;   /* the cursor, in screen pixels */

BOOL GetCursorPos(LPPOINT p)
{
    if (!p) return FALSE;
    p->x = s_mouse_x;
    p->y = s_mouse_y;
    return TRUE;
}

typedef struct { int x, y; } XY;
static void SDLCALL warp_cb(void *v)
{
    XY *p = (XY *)v;
    SDL_WarpMouseGlobal((float)p->x, (float)p->y);
}

BOOL SetCursorPos(int x, int y)
{
    XY p = { x, y };
    ui_call(warp_cb, &p);
    s_mouse_x = x; s_mouse_y = y;
    return TRUE;
}

BOOL ClipCursor(const RECT *r)
{
    int changed;
    pthread_mutex_lock(&s_lock);
    changed = r ? (!s_clip_on || memcmp(&s_clip, r, sizeof *r)) : s_clip_on;
    if (r) { s_clip = *r; s_clip_on = 1; } else s_clip_on = 0;
    pthread_mutex_unlock(&s_lock);
    if (changed) ui_call(apply_mouse_mode_cb, NULL);
    return TRUE;
}

BOOL GetClipCursor(LPRECT r)
{
    if (!r) return FALSE;
    pthread_mutex_lock(&s_lock);
    if (s_clip_on) *r = s_clip;
    else { r->left = r->top = -32768; r->right = r->bottom = 32767; }
    pthread_mutex_unlock(&s_lock);
    return TRUE;
}

static void SDLCALL capture_cb(void *v) { SDL_CaptureMouse(v != NULL); }

HWND SetCapture(HWND w)
{
    HWND old;
    pthread_mutex_lock(&s_lock);
    old = s_capture;
    s_capture = w;
    pthread_mutex_unlock(&s_lock);
    if (old != w) { ui_call(capture_cb, (void *)w); ui_call(apply_mouse_mode_cb, NULL); }
    return old;
}

BOOL ReleaseCapture(void)
{
    HWND old;
    pthread_mutex_lock(&s_lock);
    old = s_capture;
    s_capture = NULL;
    pthread_mutex_unlock(&s_lock);
    if (old) {
        ui_call(capture_cb, NULL);
        ui_call(apply_mouse_mode_cb, NULL);
        PostMessageA(old, WM_CAPTURECHANGED, 0, 0);
    }
    return TRUE;
}

HWND GetCapture(void) { return s_capture; }

BOOL TrackMouseEvent(LPTRACKMOUSEEVENT t)
{
    if (!t) return FALSE;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(t->hwndTrack); if (w) w->track_leave = !(t->dwFlags & TME_CANCEL) && (t->dwFlags & TME_LEAVE); }
    pthread_mutex_unlock(&s_lock);
    return TRUE;
}

/* ==== Rectangles and points ==================================================================================== */
BOOL EqualRect(const RECT *a, const RECT *b)
{
    return a && b && a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
BOOL SetRect(LPRECT r, int l, int t, int rt, int b)
{
    if (!r) return FALSE;
    r->left = l; r->top = t; r->right = rt; r->bottom = b;
    return TRUE;
}
BOOL SetRectEmpty(LPRECT r) { return SetRect(r, 0, 0, 0, 0); }
BOOL IsRectEmpty(const RECT *r) { return !r || r->right <= r->left || r->bottom <= r->top; }
BOOL PtInRect(const RECT *r, POINT p) { return r && p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
BOOL OffsetRect(LPRECT r, int dx, int dy)
{
    if (!r) return FALSE;
    r->left += dx; r->right += dx; r->top += dy; r->bottom += dy;
    return TRUE;
}
BOOL IntersectRect(LPRECT out, const RECT *a, const RECT *b)
{
    RECT r;
    if (!out || !a || !b) return FALSE;
    r.left = a->left > b->left ? a->left : b->left;
    r.top = a->top > b->top ? a->top : b->top;
    r.right = a->right < b->right ? a->right : b->right;
    r.bottom = a->bottom < b->bottom ? a->bottom : b->bottom;
    if (r.right <= r.left || r.bottom <= r.top) { SetRectEmpty(out); return FALSE; }
    *out = r;
    return TRUE;
}

static int wnd_origin(HWND h, int *x, int *y)
{
    int ok = 0;
    *x = *y = 0;
    if (!h) return 1;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) { *x = w->x; *y = w->y; ok = 1; } }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

BOOL ScreenToClient(HWND h, LPPOINT p)
{
    int x, y;
    if (!p || !wnd_origin(h, &x, &y)) return FALSE;
    p->x -= x; p->y -= y;
    return TRUE;
}
BOOL ClientToScreen(HWND h, LPPOINT p)
{
    int x, y;
    if (!p || !wnd_origin(h, &x, &y)) return FALSE;
    p->x += x; p->y += y;
    return TRUE;
}
int MapWindowPoints(HWND from, HWND to, LPPOINT pts, UINT n)
{
    int fx, fy, tx, ty;
    UINT i;
    wnd_origin(from, &fx, &fy);
    wnd_origin(to, &tx, &ty);
    for (i = 0; pts && i < n; i++) { pts[i].x += fx - tx; pts[i].y += fy - ty; }
    return MAKELONG((WORD)(fx - tx), (WORD)(fy - ty));
}

/* ==== Window operations on the UI thread ======================================================================= */
enum { OP_CREATE, OP_DESTROY, OP_SHOW, OP_SETPOS, OP_TITLE, OP_STYLE, OP_RAISE, OP_FLASH, OP_ONTOP };
typedef struct {
    int op;
    HWND h;
    int a, b, c, d;
    UINT flags;
    DWORD style, ex;
    const char *s;
    int ret;
    Wnd *out;
} UiOp;

static void wnd_refresh(Wnd *w)    /* UI thread, s_lock held: geometry and state from SDL */
{
    int px, py, lw, lh;
    SDL_WindowFlags f = SDL_GetWindowFlags(w->sdl);
    SDL_GetWindowSizeInPixels(w->sdl, &w->cw, &w->ch);
    SDL_GetWindowSize(w->sdl, &lw, &lh);
    w->density = lw > 0 ? (float)w->cw / (float)lw : 1.0f;
    if (w->density <= 0) w->density = 1.0f;
    SDL_GetWindowPosition(w->sdl, &px, &py);
    w->x = (int)(px * w->density);
    w->y = (int)(py * w->density);
    w->visible = !(f & SDL_WINDOW_HIDDEN);
    w->minimized = (f & SDL_WINDOW_MINIMIZED) != 0;
    w->maximized = (f & SDL_WINDOW_MAXIMIZED) != 0;
    w->fullscreen = (f & SDL_WINDOW_FULLSCREEN) != 0;
}

static void apply_style(Wnd *w)    /* UI thread */
{
    if (w->fullscreen) return;
    SDL_SetWindowBordered(w->sdl, (w->style & WS_CAPTION) == WS_CAPTION || (w->style & WS_THICKFRAME));
    SDL_SetWindowResizable(w->sdl, (w->style & WS_THICKFRAME) != 0);
}

/* The display a window is on, in pixels. */
static void display_rect(SDL_DisplayID d, RECT *r, int usable)
{
    SDL_Rect b;
    const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(d);
    float density = m && m->pixel_density > 0 ? m->pixel_density : 1.0f;
    if (!(usable ? SDL_GetDisplayUsableBounds(d, &b) : SDL_GetDisplayBounds(d, &b))) { b.x = b.y = 0; b.w = 1920; b.h = 1080; }
    r->left = (LONG)(b.x * density);
    r->top = (LONG)(b.y * density);
    r->right = r->left + (LONG)(b.w * density);
    r->bottom = r->top + (LONG)(b.h * density);
}

static void SDLCALL ui_op(void *v)
{
    UiOp *o = (UiOp *)v;
    Wnd *w;
    if (o->op == OP_CREATE) {
        SDL_WindowFlags f = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
        SDL_Window *s;
        int i, lw, lh;
        float density;
        if (o->style & WS_THICKFRAME) f |= SDL_WINDOW_RESIZABLE;
        if (!((o->style & WS_CAPTION) == WS_CAPTION || (o->style & WS_THICKFRAME))) f |= SDL_WINDOW_BORDERLESS;
        if (o->ex & WS_EX_TOPMOST) f |= SDL_WINDOW_ALWAYS_ON_TOP;
        s = SDL_CreateWindow(o->s, o->c > 0 ? o->c : 640, o->d > 0 ? o->d : 480, f);
        if (!s) { fprintf(stderr, "[WINDOW] SDL_CreateWindow: %s\n", SDL_GetError()); o->ret = 0; return; }
        /* Sizes asked for are pixels: on a high-density display the window is smaller in SDL's units. */
        SDL_GetWindowSize(s, &lw, &lh);
        { int pw, ph; SDL_GetWindowSizeInPixels(s, &pw, &ph); density = lw > 0 ? (float)pw / lw : 1.0f; }
        if (density > 1.01f && o->c > 0 && o->d > 0)
            SDL_SetWindowSize(s, (int)(o->c / density + 0.5f), (int)(o->d / density + 0.5f));
        if (o->a != CW_USEDEFAULT) SDL_SetWindowPosition(s, (int)(o->a / density), (int)(o->b / density));
        else SDL_SetWindowPosition(s, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_StartTextInput(s);
        pthread_mutex_lock(&s_lock);
        for (i = 0; i < MAXW && s_w[i].used; i++) {}
        if (i == MAXW) { pthread_mutex_unlock(&s_lock); SDL_DestroyWindow(s); o->ret = 0; return; }
        w = &s_w[i];
        memset(w, 0, sizeof *w);
        w->used = 1;
        w->sdl = s;
        w->id = SDL_GetWindowID(s);
        wnd_refresh(w);
        w->normal.left = w->x; w->normal.top = w->y;
        w->normal.right = w->x + w->cw; w->normal.bottom = w->y + w->ch;
        o->out = w;
        pthread_mutex_unlock(&s_lock);
        o->ret = 1;
        return;
    }

    pthread_mutex_lock(&s_lock);
    w = wnd_of(o->h);
    if (!w) { pthread_mutex_unlock(&s_lock); o->ret = 0; return; }
    switch (o->op) {
    case OP_DESTROY: {
        SDL_Window *s = w->sdl;
        if (s_focus == o->h) s_focus = NULL;
        if (s_capture == o->h) s_capture = NULL;
        memset(w, 0, sizeof *w);
        pthread_mutex_unlock(&s_lock);
        SDL_StopTextInput(s);
        SDL_DestroyWindow(s);
        o->ret = 1;
        return;
    }
    case OP_SHOW: {
        SDL_Window *s = w->sdl;
        int cmd = o->a;
        o->ret = w->visible;
        pthread_mutex_unlock(&s_lock);
        switch (cmd) {
        case SW_HIDE: SDL_HideWindow(s); break;
        case SW_SHOWMINIMIZED: case SW_MINIMIZE: case SW_SHOWMINNOACTIVE: case SW_FORCEMINIMIZE:
            SDL_ShowWindow(s); SDL_MinimizeWindow(s); break;
        case SW_SHOWMAXIMIZED: SDL_ShowWindow(s); SDL_MaximizeWindow(s); break;
        case SW_RESTORE: case SW_SHOWNORMAL: SDL_ShowWindow(s); SDL_RestoreWindow(s); break;
        default: SDL_ShowWindow(s); break;
        }
        SDL_SyncWindow(s);
        pthread_mutex_lock(&s_lock);
        if ((w = wnd_of(o->h)) != NULL) wnd_refresh(w);
        pthread_mutex_unlock(&s_lock);
        return;
    }
    case OP_SETPOS: {
        SDL_Window *s = w->sdl;
        float dens = w->density > 0 ? w->density : 1.0f;
        UINT fl = o->flags;
        int x = o->a, y = o->b, cx = o->c, cy = o->d;
        DWORD style = w->style;
        int full_now = w->fullscreen, want_full = 0;
        if (fl & SWP_NOMOVE) { x = w->x; y = w->y; }
        if (fl & SWP_NOSIZE) { cx = w->cw; cy = w->ch; }
        pthread_mutex_unlock(&s_lock);
        /* A window without a caption or frame that covers its display is borderless fullscreen: SDL's desktop
         * fullscreen, which every Linux desktop handles (and which keeps the swap chain's size the display's). */
        if (!(style & (WS_CAPTION | WS_THICKFRAME))) {
            RECT mr;
            display_rect(SDL_GetDisplayForWindow(s), &mr, 0);
            want_full = x <= mr.left && y <= mr.top && x + cx >= mr.right && y + cy >= mr.bottom;
        }
        if (want_full != full_now) {
            SDL_SetWindowFullscreenMode(s, NULL);
            SDL_SetWindowFullscreen(s, want_full);
        }
        if (!want_full) {
            if (fl & SWP_FRAMECHANGED) {
                SDL_SetWindowBordered(s, (style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME));
                SDL_SetWindowResizable(s, (style & WS_THICKFRAME) != 0);
            }
            if (!(fl & SWP_NOSIZE)) SDL_SetWindowSize(s, (int)(cx / dens + 0.5f), (int)(cy / dens + 0.5f));
            if (!(fl & SWP_NOMOVE)) SDL_SetWindowPosition(s, (int)(x / dens), (int)(y / dens));
        }
        if (!(fl & SWP_NOZORDER) && (o->h == HWND_TOPMOST || o->h == HWND_NOTOPMOST)) {}
        if (fl & SWP_SHOWWINDOW) SDL_ShowWindow(s);
        if (fl & SWP_HIDEWINDOW) SDL_HideWindow(s);
        if (!(fl & SWP_NOACTIVATE) && (fl & SWP_SHOWWINDOW)) SDL_RaiseWindow(s);
        SDL_SyncWindow(s);
        pthread_mutex_lock(&s_lock);
        if ((w = wnd_of(o->h)) != NULL) wnd_refresh(w);
        pthread_mutex_unlock(&s_lock);
        o->ret = 1;
        return;
    }
    case OP_TITLE: {
        SDL_Window *s = w->sdl;
        pthread_mutex_unlock(&s_lock);
        SDL_SetWindowTitle(s, o->s);
        o->ret = 1;
        return;
    }
    case OP_STYLE:
        apply_style(w);
        pthread_mutex_unlock(&s_lock);
        o->ret = 1;
        return;
    case OP_RAISE: {
        SDL_Window *s = w->sdl;
        pthread_mutex_unlock(&s_lock);
        SDL_RaiseWindow(s);
        o->ret = 1;
        return;
    }
    case OP_FLASH: {
        SDL_Window *s = w->sdl;
        pthread_mutex_unlock(&s_lock);
        SDL_FlashWindow(s, SDL_FLASH_BRIEFLY);
        o->ret = 1;
        return;
    }
    case OP_ONTOP: {
        SDL_Window *s = w->sdl;
        pthread_mutex_unlock(&s_lock);
        SDL_SetWindowAlwaysOnTop(s, o->a != 0);
        o->ret = 1;
        return;
    }
    }
    pthread_mutex_unlock(&s_lock);
}

static int run_op(UiOp *o) { o->ret = 0; ui_call(ui_op, o); return o->ret; }

static HWND create_window(DWORD ex, const char *cls, const char *title, DWORD style, int x, int y, int cw, int ch,
                          HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    UiOp o;
    int ci;
    WNDPROC proc;
    HWND h;
    CREATESTRUCTA cs;

    pthread_mutex_lock(&s_lock);
    ci = cls ? find_class(cls) : -1;
    proc = ci >= 0 ? s_class[ci].proc : NULL;
    pthread_mutex_unlock(&s_lock);
    if (ci < 0) { SetLastError(1407 /* ERROR_CANNOT_FIND_WND_CLASS */); return NULL; }
    if (parent == HWND_MESSAGE) { SetLastError(ERROR_NOT_SUPPORTED); return NULL; }

    memset(&o, 0, sizeof o);
    o.op = OP_CREATE;
    o.style = style; o.ex = ex;
    o.a = x; o.b = y;
    o.c = cw == CW_USEDEFAULT ? 1280 : cw;
    o.d = ch == CW_USEDEFAULT || cw == CW_USEDEFAULT ? 720 : ch;
    o.s = title ? title : "";
    if (!run_op(&o) || !o.out) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }

    pthread_mutex_lock(&s_lock);
    o.out->proc = proc;
    o.out->style = style & ~WS_VISIBLE;
    o.out->ex = ex;
    o.out->tid = GetCurrentThreadId();
    o.out->cls = ci;
    o.out->inst = inst;
    o.out->parent = parent;
    o.out->ctl_id = (LONG_PTR)menu;
    snprintf(o.out->title, sizeof o.out->title, "%s", title ? title : "");
    h = (HWND)o.out->sdl;
    pthread_mutex_unlock(&s_lock);
    my_queue();

    /* What Windows sends while it creates a window. */
    memset(&cs, 0, sizeof cs);
    cs.lpCreateParams = param; cs.hInstance = inst; cs.hMenu = menu; cs.hwndParent = parent;
    cs.x = x; cs.y = y; cs.cx = o.c; cs.cy = o.d; cs.style = (LONG)style; cs.lpszName = title; cs.lpszClass = cls;
    cs.dwExStyle = ex;
    if (proc) {
        RECT r;
        if (!proc(h, WM_NCCREATE, 0, (LPARAM)&cs) || proc(h, WM_CREATE, 0, (LPARAM)&cs) == -1) {
            DestroyWindow(h);
            return NULL;
        }
        GetClientRect(h, &r);
        proc(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(r.right, r.bottom));
        { int wx, wy; wnd_origin(h, &wx, &wy); proc(h, WM_MOVE, 0, MAKELPARAM(wx, wy)); }
    }
    if (style & WS_VISIBLE) ShowWindow(h, SW_SHOW);
    return h;
}

HWND CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
                     HMENU menu, HINSTANCE inst, LPVOID param)
{
    if (is_atom(cls)) { SetLastError(ERROR_NOT_SUPPORTED); return NULL; }
    return create_window(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
}

HWND CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
                     HMENU menu, HINSTANCE inst, LPVOID param)
{
    char c[64], t[256];
    if (is_atom(cls)) { SetLastError(ERROR_NOT_SUPPORTED); return NULL; }
    utf8_of(cls, c, sizeof c);
    utf8_of(title, t, sizeof t);
    return create_window(ex, c, t, style, x, y, w, h, parent, menu, inst, param);
}

BOOL DestroyWindow(HWND h)
{
    UiOp o;
    WNDPROC p = proc_of(h);
    if (!p && !w32_sdl_window(h)) { SetLastError(1400); return FALSE; }
    if (p) { p(h, WM_DESTROY, 0, 0); p(h, WM_NCDESTROY, 0, 0); }
    memset(&o, 0, sizeof o);
    o.op = OP_DESTROY; o.h = h;
    run_op(&o);
    ui_call(apply_mouse_mode_cb, NULL);
    return TRUE;
}

LRESULT DefWindowProcA(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_NCCREATE: return TRUE;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_F4 && (lp & (1L << 29))) PostMessageA(h, WM_SYSCOMMAND, SC_CLOSE, 0);
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_CLOSE) PostMessageA(h, WM_CLOSE, 0, 0);
        else if ((wp & 0xFFF0) == SC_MINIMIZE) ShowWindow(h, SW_MINIMIZE);
        else if ((wp & 0xFFF0) == SC_MAXIMIZE) ShowWindow(h, SW_MAXIMIZE);
        else if ((wp & 0xFFF0) == SC_RESTORE) ShowWindow(h, SW_RESTORE);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            HCURSOR c = (HCURSOR)IDC_ARROW;
            pthread_mutex_lock(&s_lock);
            { Wnd *w = wnd_of(h); if (w && w->cls >= 0) c = s_class[w->cls].cursor; }
            pthread_mutex_unlock(&s_lock);
            SetCursor(c);
            return TRUE;
        }
        return FALSE;
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: return HTCLIENT;
    }
    return 0;
}
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM wp, LPARAM lp) { return DefWindowProcA(h, m, wp, lp); }

BOOL ShowWindow(HWND h, int cmd)
{
    UiOp o;
    memset(&o, 0, sizeof o);
    o.op = OP_SHOW; o.h = h; o.a = cmd;
    run_op(&o);
    return o.ret;
}
BOOL ShowWindowAsync(HWND h, int cmd) { return ShowWindow(h, cmd); }
BOOL UpdateWindow(HWND h) { return w32_sdl_window(h) != NULL; }

BOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    UiOp o;
    memset(&o, 0, sizeof o);
    if (!(flags & SWP_NOZORDER) && (after == HWND_TOPMOST || after == HWND_NOTOPMOST)) {
        o.op = OP_ONTOP; o.h = h; o.a = after == HWND_TOPMOST;
        run_op(&o);
    }
    o.op = OP_SETPOS; o.h = h; o.a = x; o.b = y; o.c = cx; o.d = cy; o.flags = flags;
    return run_op(&o);
}

BOOL MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    (void)repaint;
    return SetWindowPos(h, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

BOOL GetClientRect(HWND h, LPRECT r)
{
    int ok = 0;
    if (!r) return FALSE;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) { r->left = r->top = 0; r->right = w->cw; r->bottom = w->ch; ok = 1; } }
    pthread_mutex_unlock(&s_lock);
    if (!ok) SetLastError(1400);
    return ok;
}

BOOL GetWindowRect(HWND h, LPRECT r)
{
    int ok = 0;
    if (!r) return FALSE;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) { r->left = w->x; r->top = w->y; r->right = w->x + w->cw; r->bottom = w->y + w->ch; ok = 1; } }
    pthread_mutex_unlock(&s_lock);
    if (!ok) SetLastError(1400);
    return ok;
}

/* The frame is the desktop's, outside what these windows measure: a window's rectangle is its client area. */
BOOL AdjustWindowRect(LPRECT r, DWORD style, BOOL menu) { (void)style; (void)menu; return r != NULL; }
BOOL AdjustWindowRectEx(LPRECT r, DWORD style, BOOL menu, DWORD ex) { (void)style; (void)menu; (void)ex; return r != NULL; }
BOOL AdjustWindowRectExForDpi(LPRECT r, DWORD style, BOOL menu, DWORD ex, UINT dpi)
{
    (void)style; (void)menu; (void)ex; (void)dpi;
    return r != NULL;
}

static LONG_PTR set_long(HWND h, int index, LONG_PTR value)
{
    LONG_PTR old = 0;
    int restyle = 0;
    pthread_mutex_lock(&s_lock);
    {
        Wnd *w = wnd_of(h);
        if (!w) { pthread_mutex_unlock(&s_lock); SetLastError(1400); return 0; }
        switch (index) {
        case GWLP_WNDPROC:   old = (LONG_PTR)w->proc; w->proc = (WNDPROC)value; break;
        case GWLP_USERDATA:  old = w->user; w->user = value; break;
        case GWLP_ID:        old = w->ctl_id; w->ctl_id = value; break;
        case GWLP_HINSTANCE: old = (LONG_PTR)w->inst; w->inst = (HINSTANCE)value; break;
        case GWLP_HWNDPARENT: old = (LONG_PTR)w->parent; w->parent = (HWND)value; break;
        case GWL_STYLE:
            old = (LONG_PTR)(w->style | (w->visible ? WS_VISIBLE : 0));
            restyle = ((DWORD)value & ~WS_VISIBLE) != w->style;
            w->style = (DWORD)value & ~(WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZE);
            break;
        case GWL_EXSTYLE:    old = (LONG_PTR)w->ex; w->ex = (DWORD)value; break;
        }
    }
    pthread_mutex_unlock(&s_lock);
    (void)restyle;   /* Windows applies a new frame at SetWindowPos(SWP_FRAMECHANGED); so does this layer. */
    SetLastError(ERROR_SUCCESS);
    return old;
}

static LONG_PTR get_long(HWND h, int index)
{
    LONG_PTR v = 0;
    pthread_mutex_lock(&s_lock);
    {
        Wnd *w = wnd_of(h);
        if (w) switch (index) {
        case GWLP_WNDPROC:   v = (LONG_PTR)w->proc; break;
        case GWLP_USERDATA:  v = w->user; break;
        case GWLP_ID:        v = w->ctl_id; break;
        case GWLP_HINSTANCE: v = (LONG_PTR)w->inst; break;
        case GWLP_HWNDPARENT: v = (LONG_PTR)w->parent; break;
        case GWL_STYLE:
            v = (LONG_PTR)(w->style | (w->visible ? WS_VISIBLE : 0) | (w->minimized ? WS_MINIMIZE : 0) |
                           (w->maximized ? WS_MAXIMIZE : 0));
            break;
        case GWL_EXSTYLE:    v = (LONG_PTR)w->ex; break;
        }
        else SetLastError(1400);
    }
    pthread_mutex_unlock(&s_lock);
    return v;
}

LONG_PTR SetWindowLongPtrA(HWND h, int index, LONG_PTR value) { return set_long(h, index, value); }
LONG_PTR SetWindowLongPtrW(HWND h, int index, LONG_PTR value) { return set_long(h, index, value); }
LONG_PTR GetWindowLongPtrA(HWND h, int index) { return get_long(h, index); }
LONG_PTR GetWindowLongPtrW(HWND h, int index) { return get_long(h, index); }

BOOL SetWindowTextA(HWND h, LPCSTR text)
{
    UiOp o;
    char t[256];
    int same = 0;
    snprintf(t, sizeof t, "%s", text ? text : "");
    pthread_mutex_lock(&s_lock);
    {
        Wnd *w = wnd_of(h);
        if (!w) { pthread_mutex_unlock(&s_lock); return FALSE; }
        same = !strcmp(w->title, t);
        memcpy(w->title, t, sizeof t);
    }
    pthread_mutex_unlock(&s_lock);
    if (same) return TRUE;
    memset(&o, 0, sizeof o);
    o.op = OP_TITLE; o.h = h; o.s = t;
    return run_op(&o);
}
BOOL SetWindowTextW(HWND h, LPCWSTR text)
{
    char t[256];
    utf8_of(text, t, sizeof t);
    return SetWindowTextA(h, t);
}

int GetWindowTextA(HWND h, LPSTR text, int count)
{
    int n = 0;
    if (!text || count <= 0) return 0;
    text[0] = 0;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) { snprintf(text, (size_t)count, "%s", w->title); n = (int)strlen(text); } }
    pthread_mutex_unlock(&s_lock);
    return n;
}
int GetWindowTextW(HWND h, LPWSTR text, int count)
{
    char t[256];
    int n;
    if (!text || count <= 0) return 0;
    GetWindowTextA(h, t, sizeof t);
    n = MultiByteToWideChar(CP_UTF8, 0, t, -1, text, count);
    if (n <= 0) { text[0] = 0; return 0; }
    return n - 1;
}

int GetClassNameA(HWND h, LPSTR name, int count)
{
    int n = 0;
    if (!name || count <= 0) return 0;
    name[0] = 0;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w && w->cls >= 0) { snprintf(name, (size_t)count, "%s", s_class[w->cls].name); n = (int)strlen(name); } }
    pthread_mutex_unlock(&s_lock);
    return n;
}

#define WND_FLAG(fn, expr) \
    BOOL fn(HWND h) { BOOL r = FALSE; pthread_mutex_lock(&s_lock); { Wnd *w = wnd_of(h); if (w) r = (expr); } \
                      pthread_mutex_unlock(&s_lock); return r; }
WND_FLAG(IsWindow, TRUE)
WND_FLAG(IsWindowVisible, w->visible != 0)
WND_FLAG(IsIconic, w->minimized != 0)
WND_FLAG(IsZoomed, w->maximized != 0)
/* Every window gets its characters as UTF-16 (WM_CHAR from SDL's text): a Unicode window, whatever its class. */
WND_FLAG(IsWindowUnicode, TRUE)
#undef WND_FLAG

BOOL IsChild(HWND parent, HWND w) { (void)parent; (void)w; return FALSE; }
BOOL EnableWindow(HWND w, BOOL enable) { (void)w; (void)enable; return FALSE; }
BOOL InvalidateRect(HWND w, const RECT *r, BOOL erase) { (void)r; (void)erase; return w32_sdl_window(w) != NULL; }
BOOL ValidateRect(HWND w, const RECT *r) { (void)r; return w32_sdl_window(w) != NULL; }

BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p)
{
    int ok = 0;
    if (!p) return FALSE;
    pthread_mutex_lock(&s_lock);
    {
        Wnd *w = wnd_of(h);
        if (w) {
            p->length = sizeof *p;
            p->flags = 0;
            p->showCmd = !w->visible ? SW_HIDE : w->minimized ? SW_SHOWMINIMIZED : w->maximized ? SW_SHOWMAXIMIZED
                                                                                                  : SW_SHOWNORMAL;
            p->ptMinPosition.x = p->ptMinPosition.y = -1;
            p->ptMaxPosition.x = p->ptMaxPosition.y = -1;
            p->rcNormalPosition = w->normal;
            ok = 1;
        }
    }
    pthread_mutex_unlock(&s_lock);
    return ok;
}

BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT *p)
{
    const RECT *r;
    if (!p) return FALSE;
    r = &p->rcNormalPosition;
    if (p->showCmd == SW_SHOWMAXIMIZED) { ShowWindow(h, SW_SHOWMAXIMIZED); return TRUE; }
    if (p->showCmd != SW_HIDE) ShowWindow(h, SW_RESTORE);
    return SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                        SWP_NOZORDER | SWP_NOACTIVATE) &&
           (p->showCmd == SW_HIDE ? (ShowWindow(h, SW_HIDE), TRUE) : TRUE);
}

DWORD GetWindowThreadProcessId(HWND h, LPDWORD pid)
{
    DWORD tid = 0;
    pthread_mutex_lock(&s_lock);
    { Wnd *w = wnd_of(h); if (w) tid = w->tid; }
    pthread_mutex_unlock(&s_lock);
    if (pid) *pid = tid ? (DWORD)getpid() : 0;
    return tid;
}

HWND GetForegroundWindow(void) { return s_focus; }
HWND GetActiveWindow(void) { return s_focus; }
HWND GetFocus(void) { return s_focus; }
HWND GetDesktopWindow(void) { return NULL; }

static HWND raise_window(HWND h)
{
    UiOp o;
    HWND old = s_focus;
    memset(&o, 0, sizeof o);
    o.op = OP_RAISE; o.h = h;
    run_op(&o);
    return old;
}
BOOL SetForegroundWindow(HWND h) { raise_window(h); return w32_sdl_window(h) != NULL; }
BOOL AllowSetForegroundWindow(DWORD pid) { (void)pid; return TRUE; }
BOOL BringWindowToTop(HWND h) { raise_window(h); return w32_sdl_window(h) != NULL; }
HWND SetActiveWindow(HWND h) { return raise_window(h); }
HWND SetFocus(HWND h) { return h ? raise_window(h) : s_focus; }

BOOL FlashWindow(HWND h, BOOL invert)
{
    UiOp o;
    (void)invert;
    memset(&o, 0, sizeof o);
    o.op = OP_FLASH; o.h = h;
    return run_op(&o);
}

HWND FindWindowA(LPCSTR cls, LPCSTR title)
{
    HWND r = NULL;
    int i;
    pthread_mutex_lock(&s_lock);
    for (i = 0; i < MAXW && !r; i++) {
        Wnd *w = &s_w[i];
        if (!w->used) continue;
        if (cls && !is_atom(cls) && (w->cls < 0 || strcasecmp(s_class[w->cls].name, cls))) continue;
        if (title && strcmp(w->title, title)) continue;
        r = (HWND)w->sdl;
    }
    pthread_mutex_unlock(&s_lock);
    return r;
}
HWND FindWindowW(LPCWSTR cls, LPCWSTR title)
{
    char c[64], t[256];
    if (cls && !is_atom(cls)) utf8_of(cls, c, sizeof c);
    if (title) utf8_of(title, t, sizeof t);
    return FindWindowA(cls && !is_atom(cls) ? c : NULL, title ? t : NULL);
}

BOOL EnumWindows(WNDENUMPROC proc, LPARAM lp)
{
    HWND list[MAXW];
    int i, n = 0;
    if (!proc) return FALSE;
    pthread_mutex_lock(&s_lock);
    for (i = 0; i < MAXW; i++) if (s_w[i].used) list[n++] = (HWND)s_w[i].sdl;
    pthread_mutex_unlock(&s_lock);
    for (i = 0; i < n; i++) if (!proc(list[i], lp)) break;
    return TRUE;
}

/* ==== SDL events -> messages (UI thread) ======================================================================= */
static void post_to(Wnd *w, UINT m, WPARAM wp, LPARAM lp)    /* s_lock held */
{
    Queue *q = queue_for(w->tid);
    queue_post(q, (HWND)w->sdl, m, wp, lp);
}

static WPARAM mk_state(void)
{
    WPARAM s = 0;
    if (s_keystate[VK_LBUTTON] & 0x80) s |= MK_LBUTTON;
    if (s_keystate[VK_RBUTTON] & 0x80) s |= MK_RBUTTON;
    if (s_keystate[VK_MBUTTON] & 0x80) s |= MK_MBUTTON;
    if (s_keystate[VK_XBUTTON1] & 0x80) s |= MK_XBUTTON1;
    if (s_keystate[VK_XBUTTON2] & 0x80) s |= MK_XBUTTON2;
    if (s_keystate[VK_SHIFT] & 0x80) s |= MK_SHIFT;
    if (s_keystate[VK_CONTROL] & 0x80) s |= MK_CONTROL;
    return s;
}

static void post_raw_mouse(Wnd *w, LONG dx, LONG dy, USHORT bflags, SHORT bdata)    /* s_lock held */
{
    RAWINPUT r;
    Wnd *t = w;
    if (!s_raw_mouse) return;
    if (s_raw_target) { t = wnd_of(s_raw_target); if (!t) return; }
    if (!t || !w->focused) return;
    memset(&r, 0, sizeof r);
    r.header.dwType = RIM_TYPEMOUSE;
    r.header.dwSize = sizeof r;
    r.header.hDevice = (HANDLE)(uintptr_t)1;
    r.data.mouse.usFlags = MOUSE_MOVE_RELATIVE;
    r.data.mouse.usButtonFlags = bflags;
    r.data.mouse.usButtonData = (USHORT)bdata;
    r.data.mouse.lLastX = dx;
    r.data.mouse.lLastY = dy;
    post_to(t, WM_INPUT, 0 /* RIM_INPUT */, (LPARAM)raw_store(&r));
}

static int vk_button(Uint8 b)
{
    switch (b) {
    case SDL_BUTTON_LEFT: return VK_LBUTTON;
    case SDL_BUTTON_RIGHT: return VK_RBUTTON;
    case SDL_BUTTON_MIDDLE: return VK_MBUTTON;
    case SDL_BUTTON_X1: return VK_XBUTTON1;
    case SDL_BUTTON_X2: return VK_XBUTTON2;
    }
    return 0;
}

static void post_all(UINT m, WPARAM wp, LPARAM lp)    /* s_lock held */
{
    int i;
    for (i = 0; i < MAXW; i++) if (s_w[i].used) post_to(&s_w[i], m, wp, lp);
}

static void route_key(const SDL_KeyboardEvent *k)
{
    Wnd *w;
    const KeyMap *km = key_by_sc(k->scancode);
    BYTE vk = vk_of(k->scancode, k->key, k->mod);
    BYTE msg_vk = vk;
    UINT scan = km ? km->scan : 0;
    int alt = (k->mod & SDL_KMOD_ALT) != 0, ctrl = (k->mod & SDL_KMOD_CTRL) != 0;
    int was_down;
    LPARAM lp;
    UINT m;

    if (!vk) return;
    was_down = (s_keystate[vk] & 0x80) != 0;
    key_set(vk, k->down);
    key_update_generic();
    /* Toggle keys report the lock's state, whoever changed it. */
    s_keystate[VK_CAPITAL] = (BYTE)((s_keystate[VK_CAPITAL] & 0x80) | ((k->mod & SDL_KMOD_CAPS) ? 1 : 0));
    s_keystate[VK_NUMLOCK] = (BYTE)((s_keystate[VK_NUMLOCK] & 0x80) | ((k->mod & SDL_KMOD_NUM) ? 1 : 0));
    s_keystate[VK_SCROLL] = (BYTE)((s_keystate[VK_SCROLL] & 0x80) | ((k->mod & SDL_KMOD_SCROLL) ? 1 : 0));

    /* The window's messages carry the generic modifier keys, as Windows' do. */
    if (vk == VK_LSHIFT || vk == VK_RSHIFT) msg_vk = VK_SHIFT;
    else if (vk == VK_LCONTROL || vk == VK_RCONTROL) msg_vk = VK_CONTROL;
    else if (vk == VK_LMENU || vk == VK_RMENU) msg_vk = VK_MENU;

    lp = 1 | ((LPARAM)(scan & 0xFF) << 16) | ((scan & 0x100) ? (1L << 24) : 0) |
         (alt ? (1L << 29) : 0) | ((k->down ? (k->repeat || was_down) : 1) ? (1L << 30) : 0) |
         (k->down ? 0 : (1UL << 31));
    if ((alt && !ctrl) || vk == VK_F10 || msg_vk == VK_MENU) m = k->down ? WM_SYSKEYDOWN : WM_SYSKEYUP;
    else m = k->down ? WM_KEYDOWN : WM_KEYUP;

    pthread_mutex_lock(&s_lock);
    w = wnd_by_id(k->windowID);
    if (!w) w = wnd_of(s_focus);
    if (w) post_to(w, m, msg_vk, lp);
    pthread_mutex_unlock(&s_lock);
}

static void route_text(const SDL_TextInputEvent *t)
{
    Wnd *w;
    const unsigned char *s = (const unsigned char *)t->text;
    pthread_mutex_lock(&s_lock);
    w = wnd_by_id(t->windowID);
    if (!w) w = wnd_of(s_focus);
    while (w && s && *s) {
        uint32_t c;
        int n = *s < 0x80 ? 1 : (*s >> 5) == 6 ? 2 : (*s >> 4) == 14 ? 3 : (*s >> 3) == 30 ? 4 : 1;
        c = n == 1 ? *s : n == 2 ? (*s & 0x1F) : n == 3 ? (*s & 0x0F) : (*s & 0x07);
        for (int i = 1; i < n && s[i]; i++) c = (c << 6) | (s[i] & 0x3F);
        s += n;
        /* WM_CHAR carries UTF-16, a surrogate pair for a character above the BMP. */
        if (c >= 0x10000) {
            c -= 0x10000;
            post_to(w, WM_CHAR, 0xD800 + (c >> 10), 1);
            post_to(w, WM_CHAR, 0xDC00 + (c & 0x3FF), 1);
        } else post_to(w, WM_CHAR, c, 1);
    }
    pthread_mutex_unlock(&s_lock);
}

static void route_window(const SDL_WindowEvent *e)
{
    Wnd *w;
    int mode_change = 0;
    pthread_mutex_lock(&s_lock);
    w = wnd_by_id(e->windowID);
    if (!w) { pthread_mutex_unlock(&s_lock); return; }
    switch (e->type) {
    case SDL_EVENT_WINDOW_SHOWN:
        wnd_refresh(w);
        post_to(w, WM_SHOWWINDOW, TRUE, 0);
        post_to(w, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w->cw, w->ch));
        break;
    case SDL_EVENT_WINDOW_HIDDEN:
        wnd_refresh(w);
        post_to(w, WM_SHOWWINDOW, FALSE, 0);
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
        post_to(w, WM_PAINT, 0, 0);
        break;
    case SDL_EVENT_WINDOW_MOVED:
        wnd_refresh(w);
        if (!w->fullscreen && !w->maximized && !w->minimized)
            OffsetRect(&w->normal, w->x - w->normal.left, w->y - w->normal.top);
        post_to(w, WM_MOVE, 0, MAKELPARAM(w->x, w->y));
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        wnd_refresh(w);
        if (!w->fullscreen && !w->maximized && !w->minimized) {
            w->normal.left = w->x; w->normal.top = w->y;
            w->normal.right = w->x + w->cw; w->normal.bottom = w->y + w->ch;
        }
        if (!w->minimized)
            post_to(w, WM_SIZE, w->maximized ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(w->cw, w->ch));
        mode_change = 1;
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
        wnd_refresh(w);
        w->minimized = 1;
        post_to(w, WM_SIZE, SIZE_MINIMIZED, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        w->focused = 1;
        s_focus = (HWND)w->sdl;
        post_to(w, WM_ACTIVATEAPP, TRUE, 0);
        post_to(w, WM_ACTIVATE, WA_ACTIVE, 0);
        post_to(w, WM_SETFOCUS, 0, 0);
        mode_change = 1;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        w->focused = 0;
        if (s_focus == (HWND)w->sdl) s_focus = NULL;
        post_to(w, WM_ACTIVATE, WA_INACTIVE, 0);
        post_to(w, WM_KILLFOCUS, 0, 0);
        post_to(w, WM_ACTIVATEAPP, FALSE, 0);
        mode_change = 1;
        break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
        w->mouse_in = 1;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        w->mouse_in = 0;
        if (w->track_leave) { w->track_leave = 0; post_to(w, WM_MOUSELEAVE, 0, 0); }
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        post_to(w, WM_CLOSE, 0, 0);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        wnd_refresh(w);
        post_to(w, WM_DISPLAYCHANGE, 32, MAKELPARAM(w->cw, w->ch));
        mode_change = 1;
        break;
    default:
        break;
    }
    pthread_mutex_unlock(&s_lock);
    if (mode_change) apply_mouse_mode();
}

static void route_mouse(const SDL_Event *e)
{
    Wnd *w;
    SDL_WindowID id = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.windowID
                    : e->type == SDL_EVENT_MOUSE_WHEEL ? e->wheel.windowID : e->button.windowID;
    pthread_mutex_lock(&s_lock);
    w = wnd_by_id(id);
    if (!w && s_capture) w = wnd_of(s_capture);
    if (!w) { pthread_mutex_unlock(&s_lock); return; }
    if (s_capture && (HWND)w->sdl != s_capture && wnd_of(s_capture)) w = wnd_of(s_capture);

    if (e->type == SDL_EVENT_MOUSE_MOTION) {
        int cx = (int)(e->motion.x * w->density), cy = (int)(e->motion.y * w->density);
        long dx, dy;
        s_mouse_x = w->x + cx; s_mouse_y = w->y + cy;
        w->rel_x += e->motion.xrel; w->rel_y += e->motion.yrel;
        dx = (long)w->rel_x; dy = (long)w->rel_y;
        w->rel_x -= (float)dx; w->rel_y -= (float)dy;
        if (dx || dy) post_raw_mouse(w, dx, dy, 0, 0);
        if (!s_relative && (cx != w->last_mx || cy != w->last_my)) {
            w->last_mx = cx; w->last_my = cy;
            post_to(w, WM_SETCURSOR, (WPARAM)w->sdl, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
            post_to(w, WM_MOUSEMOVE, mk_state(), MAKELPARAM(cx, cy));
        }
    } else if (e->type == SDL_EVENT_MOUSE_WHEEL) {
        float y = e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e->wheel.y : e->wheel.y;
        float x = e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e->wheel.x : e->wheel.x;
        int dy, dx;
        w->wheel += y * WHEEL_DELTA; w->hwheel += x * WHEEL_DELTA;
        dy = (int)w->wheel; dx = (int)w->hwheel;
        w->wheel -= (float)dy; w->hwheel -= (float)dx;
        if (dy) {
            post_to(w, WM_MOUSEWHEEL, MAKEWPARAM(mk_state(), (WORD)(SHORT)dy), MAKELPARAM(s_mouse_x, s_mouse_y));
            post_raw_mouse(w, 0, 0, RI_MOUSE_WHEEL, (SHORT)dy);
        }
        if (dx) {
            post_to(w, WM_MOUSEHWHEEL, MAKEWPARAM(mk_state(), (WORD)(SHORT)dx), MAKELPARAM(s_mouse_x, s_mouse_y));
            post_raw_mouse(w, 0, 0, RI_MOUSE_HWHEEL, (SHORT)dx);
        }
    } else {
        int down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        int vk = vk_button(e->button.button);
        int cx = (int)(e->button.x * w->density), cy = (int)(e->button.y * w->density);
        int dbl = down && e->button.clicks == 2 && w->cls >= 0 && (s_class[w->cls].style & CS_DBLCLKS);
        UINT m = 0;
        WPARAM wp;
        USHORT rf = 0;
        if (!vk) { pthread_mutex_unlock(&s_lock); return; }
        key_set(vk, down);
        wp = mk_state();
        switch (vk) {
        case VK_LBUTTON: m = down ? (dbl ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN) : WM_LBUTTONUP;
                         rf = down ? RI_MOUSE_LEFT_BUTTON_DOWN : RI_MOUSE_LEFT_BUTTON_UP; break;
        case VK_RBUTTON: m = down ? (dbl ? WM_RBUTTONDBLCLK : WM_RBUTTONDOWN) : WM_RBUTTONUP;
                         rf = down ? RI_MOUSE_RIGHT_BUTTON_DOWN : RI_MOUSE_RIGHT_BUTTON_UP; break;
        case VK_MBUTTON: m = down ? (dbl ? WM_MBUTTONDBLCLK : WM_MBUTTONDOWN) : WM_MBUTTONUP;
                         rf = down ? RI_MOUSE_MIDDLE_BUTTON_DOWN : RI_MOUSE_MIDDLE_BUTTON_UP; break;
        default:
            m = down ? (dbl ? WM_XBUTTONDBLCLK : WM_XBUTTONDOWN) : WM_XBUTTONUP;
            wp = MAKEWPARAM(wp, vk == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2);
            rf = vk == VK_XBUTTON1 ? (down ? RI_MOUSE_BUTTON_4_DOWN : RI_MOUSE_BUTTON_4_UP)
                                   : (down ? RI_MOUSE_BUTTON_5_DOWN : RI_MOUSE_BUTTON_5_UP);
        }
        post_raw_mouse(w, 0, 0, rf, 0);
        if (s_relative) { cx = w->last_mx; cy = w->last_my; }
        post_to(w, m, wp, MAKELPARAM(cx, cy));
    }
    pthread_mutex_unlock(&s_lock);
}

/* Files dropped on a window: collected from DROP_BEGIN to DROP_COMPLETE, then one WM_DROPFILES (HDROP) for a window that
 * called DragAcceptFiles, with the cursor position in client pixels (DragQueryPoint's). */
struct HDROP__ { UINT count; POINT pt; wchar_t **files; };
static struct HDROP__ *s_drop;
static SDL_WindowID s_drop_win;

static void route_drop(const SDL_DropEvent *d)
{
    Wnd *w;
    if (d->type == SDL_EVENT_DROP_BEGIN || !s_drop) {
        if (!s_drop) s_drop = (struct HDROP__ *)calloc(1, sizeof *s_drop);
        if (!s_drop) return;
        s_drop_win = d->windowID;
        if (d->type == SDL_EVENT_DROP_BEGIN) return;
    }
    if (d->type == SDL_EVENT_DROP_FILE && d->data) {
        wchar_t **f = (wchar_t **)realloc(s_drop->files, (s_drop->count + 1) * sizeof *f);
        size_t n = strlen(d->data) + 8;
        if (!f) return;
        s_drop->files = f;
        f[s_drop->count] = (wchar_t *)malloc(n * sizeof(wchar_t));
        if (f[s_drop->count] && w32_path_to_wide(d->data, f[s_drop->count], n)) s_drop->count++;
        s_drop->pt.x = (LONG)d->x; s_drop->pt.y = (LONG)d->y;
        return;
    }
    if (d->type != SDL_EVENT_DROP_COMPLETE) return;
    pthread_mutex_lock(&s_lock);
    w = wnd_by_id(s_drop_win ? s_drop_win : d->windowID);
    if (w && w->accept_drop && s_drop->count) {
        s_drop->pt.x = (LONG)(s_drop->pt.x * w->density); s_drop->pt.y = (LONG)(s_drop->pt.y * w->density);
        post_to(w, WM_DROPFILES, (WPARAM)s_drop, 0);
        s_drop = NULL;
    }
    pthread_mutex_unlock(&s_lock);
    if (s_drop) { DragFinish(s_drop); s_drop = NULL; }
    s_drop_win = 0;
}

VOID DragAcceptFiles(HWND h, BOOL accept)
{
    Wnd *w;
    pthread_mutex_lock(&s_lock);
    if ((w = wnd_of(h)) != NULL) w->accept_drop = accept != 0;
    pthread_mutex_unlock(&s_lock);
}

UINT DragQueryFileW(HDROP d, UINT index, LPWSTR out, UINT count)
{
    size_t n;
    if (!d) return 0;
    if (index == 0xFFFFFFFFu) return d->count;
    if (index >= d->count) return 0;
    n = wcslen(d->files[index]);
    if (!out) return (UINT)n;
    if (!count) return 0;
    if (n >= count) n = count - 1;
    wmemcpy(out, d->files[index], n);
    out[n] = 0;
    return (UINT)n;
}

BOOL DragQueryPoint(HDROP d, LPPOINT pt) { if (d && pt) *pt = d->pt; return TRUE; }

VOID DragFinish(HDROP d)
{
    UINT i;
    if (!d) return;
    for (i = 0; i < d->count; i++) free(d->files[i]);
    free(d->files);
    free(d);
}

static void route_event(const SDL_Event *e)
{
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        route_key(&e->key);
        break;
    case SDL_EVENT_TEXT_INPUT:
        route_text(&e->text);
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        route_mouse(e);
        break;
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
        pthread_mutex_lock(&s_lock);
        post_all(WM_DISPLAYCHANGE, 32, 0);
        pthread_mutex_unlock(&s_lock);
        break;
    case SDL_EVENT_DROP_BEGIN:
    case SDL_EVENT_DROP_FILE:
    case SDL_EVENT_DROP_COMPLETE:
        route_drop(&e->drop);
        break;
    case SDL_EVENT_KEYMAP_CHANGED:
        pthread_mutex_lock(&s_lock);
        post_all(WM_INPUTLANGCHANGE, 0, (LPARAM)GetKeyboardLayout(0));
        pthread_mutex_unlock(&s_lock);
        break;
    default:
        if (e->type >= SDL_EVENT_WINDOW_FIRST && e->type <= SDL_EVENT_WINDOW_LAST) route_window(&e->window);
        break;
    }
}

/* ==== Displays ================================================================================================= */
typedef struct { int op; HWND h; POINT p; RECT r; SDL_DisplayID d; DWORD idx; DEVMODEW *dm; int ret; int metric; float f; } DispOp;
enum { D_FOR_WINDOW, D_FOR_POINT, D_INFO, D_MODE, D_METRIC, D_SCALE, D_PRIMARY };

static void SDLCALL disp_op(void *v)
{
    DispOp *o = (DispOp *)v;
    switch (o->op) {
    case D_FOR_WINDOW: {
        SDL_Window *s = (SDL_Window *)w32_sdl_window(o->h);
        o->d = s ? SDL_GetDisplayForWindow(s) : SDL_GetPrimaryDisplay();
        break;
    }
    case D_FOR_POINT: {
        SDL_Point p = { (int)o->p.x, (int)o->p.y };
        o->d = SDL_GetDisplayForPoint(&p);
        break;
    }
    case D_PRIMARY:
        o->d = SDL_GetPrimaryDisplay();
        break;
    case D_INFO:
        display_rect(o->d, &o->r, 0);
        o->ret = 1;
        break;
    case D_MODE: {
        const SDL_DisplayMode *m = NULL;
        SDL_DisplayMode **list = NULL;
        int n = 0;
        if (o->idx == ENUM_CURRENT_SETTINGS || o->idx == ENUM_REGISTRY_SETTINGS) m = SDL_GetDesktopDisplayMode(o->d);
        else {
            list = SDL_GetFullscreenDisplayModes(o->d, &n);
            if (list && (int)o->idx < n) m = list[o->idx];
        }
        if (m) {
            float pd = m->pixel_density > 0 ? m->pixel_density : 1.0f;
            o->dm->dmPelsWidth = (DWORD)(m->w * pd);
            o->dm->dmPelsHeight = (DWORD)(m->h * pd);
            o->dm->dmBitsPerPel = 32;
            o->dm->dmDisplayFrequency = (DWORD)(m->refresh_rate + 0.5f);
            o->dm->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_POSITION;
            { RECT r; display_rect(o->d, &r, 0); o->dm->dmPosition.x = r.left; o->dm->dmPosition.y = r.top; }
            o->ret = 1;
        }
        SDL_free(list);
        break;
    }
    case D_METRIC: {
        RECT r;
        int n = 0;
        SDL_DisplayID *ids;
        display_rect(SDL_GetPrimaryDisplay(), &r, 0);
        switch (o->metric) {
        case SM_CXSCREEN: o->ret = r.right - r.left; break;
        case SM_CYSCREEN: o->ret = r.bottom - r.top; break;
        case SM_CMONITORS: ids = SDL_GetDisplays(&n); SDL_free(ids); o->ret = n; break;
        case SM_XVIRTUALSCREEN: case SM_YVIRTUALSCREEN: case SM_CXVIRTUALSCREEN: case SM_CYVIRTUALSCREEN: {
            RECT u = r;
            ids = SDL_GetDisplays(&n);
            for (int i = 0; ids && i < n; i++) {
                RECT d;
                display_rect(ids[i], &d, 0);
                if (d.left < u.left) u.left = d.left;
                if (d.top < u.top) u.top = d.top;
                if (d.right > u.right) u.right = d.right;
                if (d.bottom > u.bottom) u.bottom = d.bottom;
            }
            SDL_free(ids);
            o->ret = o->metric == SM_XVIRTUALSCREEN ? u.left : o->metric == SM_YVIRTUALSCREEN ? u.top
                   : o->metric == SM_CXVIRTUALSCREEN ? u.right - u.left : u.bottom - u.top;
            break;
        }
        }
        break;
    }
    case D_SCALE: {
        SDL_Window *s = o->h ? (SDL_Window *)w32_sdl_window(o->h) : NULL;
        o->f = s ? SDL_GetWindowDisplayScale(s) : SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
        if (o->f <= 0) o->f = 1.0f;
        break;
    }
    }
}

static void run_disp(DispOp *o)
{
    if (!w32_ui_ensure()) return;
    ui_call(disp_op, o);
}

HMONITOR MonitorFromWindow(HWND w, DWORD flags)
{
    DispOp o;
    (void)flags;
    memset(&o, 0, sizeof o);
    o.op = D_FOR_WINDOW; o.h = w;
    run_disp(&o);
    return (HMONITOR)(uintptr_t)o.d;
}
HMONITOR MonitorFromPoint(POINT p, DWORD flags)
{
    DispOp o;
    memset(&o, 0, sizeof o);
    o.op = D_FOR_POINT; o.p = p;
    run_disp(&o);
    if (!o.d && flags != MONITOR_DEFAULTTONULL) { o.op = D_PRIMARY; run_disp(&o); }
    return (HMONITOR)(uintptr_t)o.d;
}
HMONITOR MonitorFromRect(const RECT *r, DWORD flags)
{
    POINT p = { 0, 0 };
    if (r) { p.x = (r->left + r->right) / 2; p.y = (r->top + r->bottom) / 2; }
    return MonitorFromPoint(p, flags);
}

BOOL GetMonitorInfoA(HMONITOR m, LPMONITORINFO info)
{
    DispOp o;
    if (!info) return FALSE;
    memset(&o, 0, sizeof o);
    o.op = D_PRIMARY;
    run_disp(&o);
    {
        SDL_DisplayID primary = o.d;
        o.op = D_INFO; o.d = m ? (SDL_DisplayID)(uintptr_t)m : primary;
        run_disp(&o);
        if (!o.ret) return FALSE;
        info->rcMonitor = o.r;
        info->rcWork = o.r;
        info->dwFlags = o.d == primary ? MONITORINFOF_PRIMARY : 0;
        if (info->cbSize >= sizeof(MONITORINFOEXA))
            snprintf(((MONITORINFOEXA *)info)->szDevice, CCHDEVICENAME, "\\\\.\\DISPLAY%u", (unsigned)o.d);
    }
    return TRUE;
}
BOOL GetMonitorInfoW(HMONITOR m, LPMONITORINFO info)
{
    BOOL r;
    DWORD size = info ? info->cbSize : 0;
    if (!info) return FALSE;
    if (size >= sizeof(MONITORINFOEXW)) info->cbSize = sizeof(MONITORINFO);
    r = GetMonitorInfoA(m, info);
    info->cbSize = size;
    if (r && size >= sizeof(MONITORINFOEXW)) swprintf(((MONITORINFOEXW *)info)->szDevice, CCHDEVICENAME, L"\\\\.\\DISPLAY1");
    return r;
}

BOOL EnumDisplaySettingsW(LPCWSTR device, DWORD mode, DEVMODEW *dm)
{
    DispOp o;
    (void)device;
    if (!dm) return FALSE;
    memset(&o, 0, sizeof o);
    o.op = D_PRIMARY;
    run_disp(&o);
    o.op = D_MODE; o.idx = mode; o.dm = dm;
    run_disp(&o);
    return o.ret;
}
BOOL EnumDisplaySettingsA(LPCSTR device, DWORD mode, DEVMODEA *dm)
{
    DEVMODEW w;
    (void)device;
    if (!dm) return FALSE;
    memset(&w, 0, sizeof w);
    if (!EnumDisplaySettingsW(NULL, mode, &w)) return FALSE;
    dm->dmFields = w.dmFields;
    dm->dmPelsWidth = w.dmPelsWidth; dm->dmPelsHeight = w.dmPelsHeight;
    dm->dmBitsPerPel = w.dmBitsPerPel; dm->dmDisplayFrequency = w.dmDisplayFrequency;
    dm->dmPosition = w.dmPosition;
    return TRUE;
}

int GetSystemMetrics(int index)
{
    DispOp o;
    switch (index) {
    case SM_CXSCREEN: case SM_CYSCREEN: case SM_CMONITORS:
    case SM_XVIRTUALSCREEN: case SM_YVIRTUALSCREEN: case SM_CXVIRTUALSCREEN: case SM_CYVIRTUALSCREEN:
        memset(&o, 0, sizeof o);
        o.op = D_METRIC; o.metric = index;
        run_disp(&o);
        return o.ret;
    case SM_CXDOUBLECLK: case SM_CYDOUBLECLK: return 4;
    case SM_CXBORDER: case SM_CYBORDER: return 1;
    case SM_CXFRAME: case SM_CYFRAME: return 4;
    case SM_CYCAPTION: return 23;
    case SM_CXVSCROLL: return 17;
    }
    return 0;
}
int GetSystemMetricsForDpi(int index, UINT dpi) { (void)dpi; return GetSystemMetrics(index); }

UINT GetDpiForWindow(HWND w)
{
    DispOp o;
    memset(&o, 0, sizeof o);
    o.op = D_SCALE; o.h = w; o.f = 1.0f;
    run_disp(&o);
    return (UINT)(USER_DEFAULT_SCREEN_DPI * o.f + 0.5f);
}
UINT GetDpiForSystem(void) { return GetDpiForWindow(NULL); }
BOOL SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT c) { (void)c; return TRUE; }
DPI_AWARENESS_CONTEXT SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT c) { (void)c; return DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2; }
BOOL SetProcessDPIAware(void) { return TRUE; }

HWND WindowFromPoint(POINT p)
{
    HWND r = NULL;
    int i;
    pthread_mutex_lock(&s_lock);
    for (i = 0; i < MAXW && !r; i++) {
        Wnd *w = &s_w[i];
        if (w->used && w->visible && p.x >= w->x && p.y >= w->y && p.x < w->x + w->cw && p.y < w->y + w->ch)
            r = (HWND)w->sdl;
    }
    pthread_mutex_unlock(&s_lock);
    return r;
}

static void SDLCALL screensaver_cb(void *v) { if (v) SDL_DisableScreenSaver(); else SDL_EnableScreenSaver(); }

DWORD SetThreadExecutionState(DWORD flags)
{
    static DWORD s_state = ES_CONTINUOUS;
    DWORD old = s_state;
    if (flags & ES_CONTINUOUS) {
        s_state = flags;
        ui_call(screensaver_cb, (flags & ES_DISPLAY_REQUIRED) ? (void *)1 : NULL);
    }
    return old;
}

BOOL SystemParametersInfoA(UINT action, UINT param, PVOID data, UINT winini)
{
    (void)param; (void)winini;
    switch (action) {
    case SPI_GETSTICKYKEYS:
        if (data) ((STICKYKEYS *)data)->dwFlags = 0;
        return TRUE;
    case SPI_SETSTICKYKEYS:
    case SPI_SETSCREENSAVEACTIVE:
        return TRUE;
    case SPI_GETSCREENSAVEACTIVE:
        if (data) *(BOOL *)data = FALSE;
        return TRUE;
    case SPI_GETMOUSESPEED:
        if (data) *(int *)data = 10;
        return TRUE;
    case SPI_GETWORKAREA: {
        MONITORINFO mi = { sizeof mi };
        if (!data || !GetMonitorInfoA(NULL, &mi)) return FALSE;
        *(RECT *)data = mi.rcWork;
        return TRUE;
    }
    }
    return FALSE;
}
BOOL SystemParametersInfoW(UINT action, UINT param, PVOID data, UINT winini)
{
    return SystemParametersInfoA(action, param, data, winini);
}

/* ==== Message boxes ============================================================================================ */
int MessageBoxA(HWND w, LPCSTR text, LPCSTR caption, UINT type)
{
    SDL_MessageBoxButtonData b[3];
    SDL_MessageBoxData d;
    int n = 0, hit = -1;
    UINT kind = type & 0xF;
    (void)w;
    memset(b, 0, sizeof b);
#define BTN(id, label, fl) do { b[n].buttonID = (id); b[n].text = (label); b[n].flags = (fl); n++; } while (0)
    switch (kind) {
    case MB_YESNO: BTN(IDYES, "Yes", SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT); BTN(IDNO, "No", SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT); break;
    case MB_YESNOCANCEL: BTN(IDYES, "Yes", SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT); BTN(IDNO, "No", 0);
                         BTN(IDCANCEL, "Cancel", SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT); break;
    case MB_OKCANCEL: BTN(IDOK, "OK", SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT); BTN(IDCANCEL, "Cancel", SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT); break;
    default: BTN(IDOK, "OK", SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT); break;
    }
#undef BTN
    if ((type & MB_DEFBUTTON2) && n > 1) {
        b[0].flags &= ~SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
        b[1].flags |= SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    }
    memset(&d, 0, sizeof d);
    d.flags = (type & 0xF0) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR
            : (type & 0xF0) == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
    d.title = caption ? caption : "";
    d.message = text ? text : "";
    d.numbuttons = n;
    d.buttons = b;
    fprintf(stderr, "[%s] %s\n", d.title, d.message);
    /* No desktop to show it on (a terminal, a test run): the box's default answer. */
    if (!SDL_ShowMessageBox(&d, &hit) || hit < 0)
        return kind == MB_YESNO ? ((type & MB_DEFBUTTON2) ? IDNO : IDYES) : kind == MB_OKCANCEL || kind == MB_YESNOCANCEL
                                ? ((type & MB_DEFBUTTON2) ? (kind == MB_OKCANCEL ? IDCANCEL : IDNO) : (kind == MB_OKCANCEL ? IDOK : IDYES))
                                : IDOK;
    return hit;
}

int MessageBoxW(HWND w, LPCWSTR text, LPCWSTR caption, UINT type)
{
    char *t, c[512];
    int n = text ? WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL) : 1;
    int r;
    t = (char *)malloc((size_t)(n > 0 ? n : 1));
    if (!t) return 0;
    t[0] = 0;
    if (text) WideCharToMultiByte(CP_UTF8, 0, text, -1, t, n, NULL, NULL);
    utf8_of(caption, c, sizeof c);
    r = MessageBoxA(w, t, c, type);
    free(t);
    return r;
}

BOOL MessageBeep(UINT type) { (void)type; return TRUE; }

BOOL FlashWindowEx(PFLASHWINFO f)
{
    if (!f) return FALSE;
    return f->dwFlags == FLASHW_STOP ? TRUE : FlashWindow(f->hwnd, TRUE);
}

/* Linux's session end is not delayed by a window: logging out ends the program (its own handlers save first). */
BOOL ShutdownBlockReasonCreate(HWND w, LPCWSTR reason) { (void)w; (void)reason; return TRUE; }
BOOL ShutdownBlockReasonDestroy(HWND w) { (void)w; return TRUE; }

ULONG_PTR GetClassLongPtrW(HWND h, int index)
{
    ULONG_PTR r = 0;
    Wnd *w;
    pthread_mutex_lock(&s_lock);
    if ((w = wnd_of(h)) != NULL && w->cls >= 0 && w->cls < s_nclass) {
        if (index == GCLP_HCURSOR) r = (ULONG_PTR)s_class[w->cls].cursor;
        else if (index == GCL_STYLE) r = s_class[w->cls].style;
    }
    pthread_mutex_unlock(&s_lock);
    return r;
}

HWND GetWindow(HWND h, UINT cmd)
{
    HWND r = NULL;
    Wnd *w;
    pthread_mutex_lock(&s_lock);
    if ((w = wnd_of(h)) != NULL && cmd == GW_OWNER && !(w->style & WS_CHILD)) r = w->parent;
    pthread_mutex_unlock(&s_lock);
    return r;
}

/* ==== File and folder pickers (the shell's dialogs, commdlg's GetOpenFileName) ================================= */
/* SDL3's dialogs (the desktop's portal, else zenity or kdialog), modal for the calling thread: shown from the UI thread,
 * answered through a callback, waited for here. kind: 0 open a file, 1 save a file, 2 pick a folder. filter_name and
 * patterns are the Windows dialog's ("Scenario (*.ma2map)", "*.ma2map;*.ma2"); either may be NULL. */
typedef struct {
    int kind;
    SDL_Window *owner;
    SDL_DialogFileFilter filter[2];
    int nfilter;
    char name[256], pattern[256], location[PATH_MAX];
    pthread_mutex_t mx;
    pthread_cond_t cv;
    int done;
    char result[PATH_MAX];
} FileDialog;

static void SDLCALL file_dialog_done(void *v, const char *const *files, int filter)
{
    FileDialog *d = (FileDialog *)v;
    (void)filter;
    pthread_mutex_lock(&d->mx);
    if (files && files[0]) snprintf(d->result, sizeof d->result, "%s", files[0]);
    d->done = 1;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mx);
}

static void SDLCALL file_dialog_show(void *v)
{
    FileDialog *d = (FileDialog *)v;
    const char *loc = d->location[0] ? d->location : NULL;
    if (d->kind == 2) SDL_ShowOpenFolderDialog(file_dialog_done, d, d->owner, loc, false);
    else if (d->kind == 1) SDL_ShowSaveFileDialog(file_dialog_done, d, d->owner, d->nfilter ? d->filter : NULL, d->nfilter, loc);
    else SDL_ShowOpenFileDialog(file_dialog_done, d, d->owner, d->nfilter ? d->filter : NULL, d->nfilter, loc, false);
}

int w32_file_dialog(int kind, HWND owner, LPCWSTR folder, LPCWSTR name, LPCWSTR filter_name, LPCWSTR patterns,
                    LPWSTR out, DWORD out_count)
{
    FileDialog *d;
    char dir[PATH_MAX], file[PATH_MAX], pat[256];
    int n, ok = 0;
    if (!out || !out_count || !w32_ui_ensure() || on_ui_thread()) return 0;
    out[0] = 0;
    d = (FileDialog *)calloc(1, sizeof *d);
    if (!d) return 0;
    d->kind = kind;
    d->owner = (SDL_Window *)w32_sdl_window(owner);
    pthread_mutex_init(&d->mx, NULL);
    pthread_cond_init(&d->cv, NULL);
    dir[0] = file[0] = 0;
    if (folder && folder[0]) { utf8_of(folder, file, sizeof file); if (!w32_path_resolve(file, dir, sizeof dir)) dir[0] = 0; }
    file[0] = 0;
    if (name && name[0]) utf8_of(name, file, sizeof file);
    if (dir[0] && file[0]) snprintf(d->location, sizeof d->location, "%s/%s", dir, file);
    else if (dir[0]) snprintf(d->location, sizeof d->location, "%s/", dir);
    else if (file[0]) snprintf(d->location, sizeof d->location, "%s", file);
    if (patterns && patterns[0] && kind != 2) {
        /* "*.ma2map;*.wav" -> "ma2map;wav"; "*.*" -> "*" */
        char *o = d->pattern, *p;
        utf8_of(patterns, pat, sizeof pat);
        for (p = strtok(pat, ";"); p; p = strtok(NULL, ";")) {
            while (*p == ' ') p++;
            if (!strncmp(p, "*.", 2)) p += 2;
            if (!strcmp(p, "*")) p = "*";
            n = snprintf(o, sizeof d->pattern - (size_t)(o - d->pattern), "%s%s", o == d->pattern ? "" : ";", p);
            if (n < 0) break;
            o += n;
        }
        if (filter_name && filter_name[0]) utf8_of(filter_name, d->name, sizeof d->name);
        else snprintf(d->name, sizeof d->name, "%s", d->pattern);
        d->filter[0].name = d->name;
        d->filter[0].pattern = d->pattern;
        d->nfilter = 1;
    }
    w32_ui_call(file_dialog_show, d);
    pthread_mutex_lock(&d->mx);
    while (!d->done) pthread_cond_wait(&d->cv, &d->mx);
    pthread_mutex_unlock(&d->mx);
    if (d->result[0]) {
        /* Windows form, as every path this layer hands back (w32_path_resolve takes it back). */
        ok = w32_path_to_wide(d->result, out, out_count) > 0;
    }
    /* (d stays allocated if SDL never answered: the wait above would not have ended.) */
    pthread_mutex_destroy(&d->mx);
    pthread_cond_destroy(&d->cv);
    free(d);
    return ok;
}

/* commdlg: the first filter pair of lpstrFilter ("Name\0*.ext;*.ext2\0...\0\0"), the initial folder and file name. */
static BOOL ofn_dialog(LPOPENFILENAMEW o, int save)
{
    LPCWSTR fname = NULL, fpat = NULL;
    wchar_t got[MAX_PATH * 4];
    if (!o || !o->lpstrFile || !o->nMaxFile) return FALSE;
    if (o->lpstrFilter && o->lpstrFilter[0]) { fname = o->lpstrFilter; fpat = fname + wcslen(fname) + 1; }
    if (!w32_file_dialog(save, o->hwndOwner, o->lpstrInitialDir, o->lpstrFile[0] ? o->lpstrFile : NULL, fname, fpat,
                         got, (DWORD)(sizeof got / sizeof got[0])))
        return FALSE;
    if (wcslen(got) + 1 > o->nMaxFile) return FALSE;
    wcscpy(o->lpstrFile, got);
    return TRUE;
}
BOOL GetOpenFileNameW(LPOPENFILENAMEW o) { return ofn_dialog(o, 0); }
BOOL GetSaveFileNameW(LPOPENFILENAMEW o) { return ofn_dialog(o, 1); }

/* ==== The clipboard (text) ===================================================================================== */
static HGLOBAL s_clip_data;
typedef struct { const char *set; char *got; } ClipOp;
static void SDLCALL clip_cb(void *v)
{
    ClipOp *o = (ClipOp *)v;
    if (o->set) SDL_SetClipboardText(o->set);
    else o->got = SDL_GetClipboardText();
}

BOOL OpenClipboard(HWND w) { (void)w; return TRUE; }
BOOL CloseClipboard(void) { return TRUE; }
BOOL EmptyClipboard(void) { return TRUE; }
BOOL IsClipboardFormatAvailable(UINT fmt) { return fmt == CF_UNICODETEXT || fmt == CF_TEXT; }

HANDLE SetClipboardData(UINT fmt, HANDLE data)
{
    ClipOp o = { NULL, NULL };
    char *u = NULL;
    if (!data) return NULL;
    if (fmt == CF_UNICODETEXT) {
        int n = WideCharToMultiByte(CP_UTF8, 0, (LPCWSTR)data, -1, NULL, 0, NULL, NULL);
        u = (char *)malloc((size_t)(n > 0 ? n : 1));
        if (!u) return NULL;
        u[0] = 0;
        WideCharToMultiByte(CP_UTF8, 0, (LPCWSTR)data, -1, u, n, NULL, NULL);
        o.set = u;
    } else if (fmt == CF_TEXT) o.set = (const char *)data;
    else return NULL;
    ui_call(clip_cb, &o);
    free(u);
    GlobalFree(data);    /* the clipboard owns what it was given */
    return data;
}

HANDLE GetClipboardData(UINT fmt)
{
    ClipOp o = { NULL, NULL };
    size_t n;
    ui_call(clip_cb, &o);
    if (!o.got) return NULL;
    if (s_clip_data) GlobalFree(s_clip_data);
    s_clip_data = NULL;
    if (fmt == CF_UNICODETEXT) {
        int wn = MultiByteToWideChar(CP_UTF8, 0, o.got, -1, NULL, 0);
        s_clip_data = GlobalAlloc(0, (SIZE_T)(wn > 0 ? wn : 1) * sizeof(WCHAR));
        if (s_clip_data) { ((WCHAR *)s_clip_data)[0] = 0; MultiByteToWideChar(CP_UTF8, 0, o.got, -1, (LPWSTR)s_clip_data, wn); }
    } else if (fmt == CF_TEXT) {
        n = strlen(o.got) + 1;
        s_clip_data = GlobalAlloc(0, n);
        if (s_clip_data) memcpy(s_clip_data, o.got, n);
    }
    SDL_free(o.got);
    return s_clip_data;
}

/* ==== Event hooks: no other process's windows are visible here ================================================= */
HWINEVENTHOOK SetWinEventHook(DWORD min, DWORD max, HMODULE m, WINEVENTPROC proc, DWORD pid, DWORD tid, DWORD flags)
{
    (void)min; (void)max; (void)m; (void)proc; (void)pid; (void)tid; (void)flags;
    return (HWINEVENTHOOK)(uintptr_t)1;
}
BOOL UnhookWinEvent(HWINEVENTHOOK h) { (void)h; return TRUE; }

/* ==== GDI: a window's pixels, for the framebuffer's software presenter ========================================= */
HDC GetDC(HWND w) { return w ? (HDC)w : (HDC)(uintptr_t)1; }
int ReleaseDC(HWND w, HDC dc) { (void)w; (void)dc; return 1; }
int SetStretchBltMode(HDC dc, int mode) { (void)dc; (void)mode; return COLORONCOLOR; }
BOOL SetBrushOrgEx(HDC dc, int x, int y, LPPOINT old) { (void)dc; (void)x; (void)y; if (old) old->x = old->y = 0; return TRUE; }
HGDIOBJ GetStockObject(int i) { return (HGDIOBJ)(uintptr_t)(i + 1); }
HBRUSH CreateSolidBrush(COLORREF c) { return (HBRUSH)(uintptr_t)(c | 0x1000000u); }
BOOL DeleteObject(HGDIOBJ o) { (void)o; return TRUE; }
HRGN CreateRectRgn(int l, int t, int r, int b) { (void)l; (void)t; (void)r; (void)b; return (HRGN)(uintptr_t)1; }

int GetDeviceCaps(HDC dc, int index)
{
    (void)dc;
    return index == LOGPIXELSX || index == LOGPIXELSY ? (int)GetDpiForSystem() : 0;
}

typedef struct { HWND h; int x, y, w, h_, sx, sy, sw, sh; const void *bits; const BITMAPINFO *bi; int ret; RECT fill; int is_fill; } BltOp;

static void SDLCALL blt_cb(void *v)
{
    BltOp *o = (BltOp *)v;
    SDL_Window *s = (SDL_Window *)w32_sdl_window(o->h);
    SDL_Surface *dst, *src;
    int bw, bh, top_down;
    SDL_Rect sr, dr;
    if (!s) return;
    /* No software surface (a video driver without a native framebuffer, such as Wayland's): nothing is drawn. */
    dst = SDL_GetWindowSurface(s);
    if (!dst) return;
    if (o->is_fill) {
        SDL_Rect r = { (int)o->fill.left, (int)o->fill.top, (int)(o->fill.right - o->fill.left), (int)(o->fill.bottom - o->fill.top) };
        SDL_FillSurfaceRect(dst, &r, SDL_MapSurfaceRGB(dst, 0, 0, 0));
        SDL_UpdateWindowSurface(s);
        o->ret = 1;
        return;
    }
    if (!o->bi || o->bi->bmiHeader.biBitCount != 32 || o->bi->bmiHeader.biCompression != BI_RGB) return;
    bw = o->bi->bmiHeader.biWidth;
    bh = o->bi->bmiHeader.biHeight;
    top_down = bh < 0;
    if (top_down) bh = -bh;
    src = SDL_CreateSurfaceFrom(bw, bh, SDL_PIXELFORMAT_XRGB8888, (void *)o->bits, bw * 4);
    if (!src) return;
    if (!top_down) SDL_FlipSurface(src, SDL_FLIP_VERTICAL);   /* bottom-up rows, as GDI stores them */
    sr.x = o->sx; sr.y = top_down ? o->sy : bh - o->sy - o->sh; sr.w = o->sw; sr.h = o->sh;
    dr.x = o->x; dr.y = o->y; dr.w = o->w; dr.h = o->h_;
    SDL_BlitSurfaceScaled(src, &sr, dst, &dr, SDL_SCALEMODE_LINEAR);
    if (!top_down) SDL_FlipSurface(src, SDL_FLIP_VERTICAL);
    SDL_DestroySurface(src);
    SDL_UpdateWindowSurface(s);
    o->ret = o->sh;
}

int StretchDIBits(HDC dc, int xd, int yd, int wd, int hd, int xs, int ys, int ws, int hs, const VOID *bits,
                  const BITMAPINFO *bi, UINT usage, DWORD rop)
{
    BltOp o;
    (void)usage; (void)rop;
    memset(&o, 0, sizeof o);
    o.h = (HWND)dc; o.x = xd; o.y = yd; o.w = wd; o.h_ = hd; o.sx = xs; o.sy = ys; o.sw = ws; o.sh = hs;
    o.bits = bits; o.bi = bi;
    ui_call(blt_cb, &o);
    return o.ret;
}

int SetDIBitsToDevice(HDC dc, int xd, int yd, DWORD w, DWORD h, int xs, int ys, UINT start, UINT lines,
                      const VOID *bits, const BITMAPINFO *bi, UINT usage)
{
    (void)start; (void)lines;
    return StretchDIBits(dc, xd, yd, (int)w, (int)h, xs, ys, (int)w, (int)h, bits, bi, usage, SRCCOPY);
}

int FillRect(HDC dc, const RECT *r, HBRUSH b)
{
    BltOp o;
    (void)b;
    if (!r) return 0;
    memset(&o, 0, sizeof o);
    o.h = (HWND)dc; o.is_fill = 1; o.fill = *r;
    ui_call(blt_cb, &o);
    return 1;
}

/* ==== XInput: the Xbox controllers among SDL's gamepads ======================================================== */
typedef struct {
    SDL_JoystickID id;
    SDL_Gamepad *pad;
    XINPUT_STATE last;
    XINPUT_VIBRATION motors;
    Uint64 rumble_ms;
} XiSlot;

static pthread_mutex_t s_xi_lock = PTHREAD_MUTEX_INITIALIZER;
static XiSlot s_xi[XUSER_MAX_COUNT];
static Uint64 s_xi_scan_ms, s_xi_update_ns;
static int s_xi_enabled = 1;

static int xi_is_xbox(SDL_JoystickID id)
{
    SDL_GamepadType t = SDL_GetGamepadTypeForID(id);
    return t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE || SDL_GetGamepadVendorForID(id) == 0x045E;
}

static void xi_scan(void)    /* s_xi_lock held */
{
    int i, j, n = 0;
    SDL_JoystickID *ids;
    Uint64 now = SDL_GetTicks();
    if (now - s_xi_scan_ms < 250 && s_xi_scan_ms) return;
    s_xi_scan_ms = now;
    for (i = 0; i < XUSER_MAX_COUNT; i++)
        if (s_xi[i].pad && !SDL_GamepadConnected(s_xi[i].pad)) {
            SDL_CloseGamepad(s_xi[i].pad);
            memset(&s_xi[i], 0, sizeof s_xi[i]);
        }
    ids = SDL_GetGamepads(&n);
    for (j = 0; ids && j < n; j++) {
        int known = 0, free_slot = -1;
        if (!xi_is_xbox(ids[j])) continue;
        for (i = 0; i < XUSER_MAX_COUNT; i++) {
            if (s_xi[i].id == ids[j]) known = 1;
            if (!s_xi[i].pad && free_slot < 0) free_slot = i;
        }
        if (known || free_slot < 0) continue;
        s_xi[free_slot].pad = SDL_OpenGamepad(ids[j]);
        if (s_xi[free_slot].pad) {
            s_xi[free_slot].id = ids[j];
            fprintf(stderr, "[XINPUT] %s is controller %d\n", SDL_GetGamepadName(s_xi[free_slot].pad), free_slot + 1);
        }
    }
    SDL_free(ids);
}

static int xi_ready(DWORD user)
{
    Uint64 now;
    if (user >= XUSER_MAX_COUNT || !w32_ui_ensure()) return 0;
    xi_scan();
    now = SDL_GetTicksNS();
    if (now - s_xi_update_ns > 1000000) { s_xi_update_ns = now; SDL_UpdateGamepads(); }
    return s_xi[user].pad != NULL;
}

static SHORT xi_axis_y(Sint16 v) { return v == -32768 ? 32767 : (SHORT)-v; }

DWORD XInputGetState(DWORD user, XINPUT_STATE *state)
{
    XINPUT_GAMEPAD g;
    SDL_Gamepad *p;
    if (!state) return ERROR_BAD_ARGUMENTS;
    pthread_mutex_lock(&s_xi_lock);
    if (!xi_ready(user)) { pthread_mutex_unlock(&s_xi_lock); memset(state, 0, sizeof *state); return ERROR_DEVICE_NOT_CONNECTED; }
    p = s_xi[user].pad;
    memset(&g, 0, sizeof g);
    if (s_xi_enabled) {
#define B(sdl, xi) if (SDL_GetGamepadButton(p, sdl)) g.wButtons |= xi
        B(SDL_GAMEPAD_BUTTON_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP);
        B(SDL_GAMEPAD_BUTTON_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN);
        B(SDL_GAMEPAD_BUTTON_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT);
        B(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT);
        B(SDL_GAMEPAD_BUTTON_START, XINPUT_GAMEPAD_START);
        B(SDL_GAMEPAD_BUTTON_BACK, XINPUT_GAMEPAD_BACK);
        B(SDL_GAMEPAD_BUTTON_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB);
        B(SDL_GAMEPAD_BUTTON_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB);
        B(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER);
        B(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER);
        B(SDL_GAMEPAD_BUTTON_SOUTH, XINPUT_GAMEPAD_A);
        B(SDL_GAMEPAD_BUTTON_EAST, XINPUT_GAMEPAD_B);
        B(SDL_GAMEPAD_BUTTON_WEST, XINPUT_GAMEPAD_X);
        B(SDL_GAMEPAD_BUTTON_NORTH, XINPUT_GAMEPAD_Y);
#undef B
        g.bLeftTrigger = (BYTE)(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) * 255 / 32767);
        g.bRightTrigger = (BYTE)(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) * 255 / 32767);
        g.sThumbLX = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX);
        g.sThumbLY = xi_axis_y(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY));
        g.sThumbRX = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTX);
        g.sThumbRY = xi_axis_y(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTY));
    }
    if (memcmp(&g, &s_xi[user].last.Gamepad, sizeof g)) {
        s_xi[user].last.Gamepad = g;
        s_xi[user].last.dwPacketNumber++;
    }
    *state = s_xi[user].last;
    pthread_mutex_unlock(&s_xi_lock);
    return ERROR_SUCCESS;
}

DWORD XInputSetState(DWORD user, XINPUT_VIBRATION *vib)
{
    Uint64 now;
    XiSlot *s;
    if (!vib) return ERROR_BAD_ARGUMENTS;
    pthread_mutex_lock(&s_xi_lock);
    if (!xi_ready(user)) { pthread_mutex_unlock(&s_xi_lock); return ERROR_DEVICE_NOT_CONNECTED; }
    s = &s_xi[user];
    now = SDL_GetTicks();
    /* SDL's rumble runs for a set time: renewed while the motors stay on, stopped when they go off. */
    if (memcmp(vib, &s->motors, sizeof *vib) || ((vib->wLeftMotorSpeed || vib->wRightMotorSpeed) && now - s->rumble_ms > 500)) {
        s->motors = *vib;
        s->rumble_ms = now;
        SDL_RumbleGamepad(s->pad, s_xi_enabled ? vib->wLeftMotorSpeed : 0, s_xi_enabled ? vib->wRightMotorSpeed : 0,
                          (vib->wLeftMotorSpeed || vib->wRightMotorSpeed) ? 1000 : 0);
    }
    pthread_mutex_unlock(&s_xi_lock);
    return ERROR_SUCCESS;
}

DWORD XInputGetCapabilities(DWORD user, DWORD flags, XINPUT_CAPABILITIES *caps)
{
    (void)flags;
    if (!caps) return ERROR_BAD_ARGUMENTS;
    pthread_mutex_lock(&s_xi_lock);
    if (!xi_ready(user)) { pthread_mutex_unlock(&s_xi_lock); return ERROR_DEVICE_NOT_CONNECTED; }
    memset(caps, 0, sizeof *caps);
    caps->Type = XINPUT_DEVTYPE_GAMEPAD;
    caps->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    caps->Flags = SDL_GetBooleanProperty(SDL_GetGamepadProperties(s_xi[user].pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)
                ? XINPUT_CAPS_FFB_SUPPORTED : 0;
    caps->Gamepad.wButtons = 0xF3FF;
    caps->Gamepad.bLeftTrigger = caps->Gamepad.bRightTrigger = 0xFF;
    caps->Gamepad.sThumbLX = caps->Gamepad.sThumbLY = caps->Gamepad.sThumbRX = caps->Gamepad.sThumbRY = (SHORT)0xFFC0;
    caps->Vibration.wLeftMotorSpeed = caps->Vibration.wRightMotorSpeed = 0xFFFF;
    pthread_mutex_unlock(&s_xi_lock);
    return ERROR_SUCCESS;
}

DWORD XInputGetBatteryInformation(DWORD user, BYTE type, XINPUT_BATTERY_INFORMATION *info)
{
    (void)type;
    if (!info) return ERROR_BAD_ARGUMENTS;
    pthread_mutex_lock(&s_xi_lock);
    if (!xi_ready(user)) { pthread_mutex_unlock(&s_xi_lock); return ERROR_DEVICE_NOT_CONNECTED; }
    pthread_mutex_unlock(&s_xi_lock);
    info->BatteryType = BATTERY_TYPE_WIRED;
    info->BatteryLevel = BATTERY_LEVEL_FULL;
    return ERROR_SUCCESS;
}

void XInputEnable(BOOL enable) { s_xi_enabled = enable != 0; }

/* ==== Locale: the user's language from the environment ========================================================= */
static const char *locale_lang(void)
{
    const char *l = getenv("LC_ALL");
    if (!l || !*l) l = getenv("LC_MESSAGES");
    if (!l || !*l) l = getenv("LANG");
    return l && *l && strcmp(l, "C") && strcmp(l, "POSIX") ? l : "en_US";
}

int GetLocaleInfoA(LCID lcid, LCTYPE type, LPSTR out, int size)
{
    char v[16];
    const char *l = locale_lang();
    (void)lcid;
    if (type & LOCALE_RETURN_NUMBER) return 0;   /* no code pages: the callers fall back to UTF-16 / CP_ACP */
    if ((type & 0xFFFF) == LOCALE_SISO639LANGNAME) { snprintf(v, sizeof v, "%.2s", l); }
    else if ((type & 0xFFFF) == LOCALE_SISO3166CTRYNAME) { snprintf(v, sizeof v, "%.2s", strlen(l) >= 5 && l[2] == '_' ? l + 3 : "US"); }
    else return 0;
    if (!out || size <= 0) return (int)strlen(v) + 1;
    snprintf(out, (size_t)size, "%s", v);
    return (int)strlen(out) + 1;
}

int GetLocaleInfoW(LCID lcid, LCTYPE type, LPWSTR out, int size)
{
    char a[16];
    int n = GetLocaleInfoA(lcid, type, a, sizeof a);
    if (!n) return 0;
    return MultiByteToWideChar(CP_UTF8, 0, a, -1, out, size);
}

int GetUserDefaultLocaleName(LPWSTR out, int size)
{
    char a[LOCALE_NAME_MAX_LENGTH];
    const char *l = locale_lang();
    size_t i;
    snprintf(a, sizeof a, "%s", l);
    for (i = 0; a[i]; i++) { if (a[i] == '.' || a[i] == '@') { a[i] = 0; break; } if (a[i] == '_') a[i] = '-'; }
    return MultiByteToWideChar(CP_UTF8, 0, a, -1, out, size);
}

LCID GetUserDefaultLCID(void) { return 0x0409; }
WORD GetUserDefaultUILanguage(void) { return 0x0409; }
