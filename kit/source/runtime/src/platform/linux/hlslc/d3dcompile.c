/* d3dcompiler for native Linux: what the D3D11 renderer and its shader cache use of d3dcompiler_47.dll.
 *
 *   D3DCompile          HLSL -> DXBC (SM4/5) through vkd3d-shader (Wine's HLSL compiler)
 *   D3DReflect          the parts of ID3D11ShaderReflection read here: the description (shader version, signature
 *                       sizes) and the input and output signatures, parsed from the DXBC container
 *   D3DCreateBlob, D3DReadFileToBlob, D3DWriteBlobToFile
 *
 * Built with DXVK's Win32 and DirectX headers only; paths go through the platform layer's resolver. */
#include <windows.h>
/* DXVK's headers are written for C++ (THIS/THIS_ empty): the C interfaces get their This parameter back. */
#undef THIS_
#undef THIS
#define THIS_ INTERFACE *This,
#define THIS  INTERFACE *This
#include <d3dcommon.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include "../include/d3d11shader_ext.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <vkd3d_shader.h>

#ifndef ERROR_FILE_NOT_FOUND
#define ERROR_FILE_NOT_FOUND 2
#endif
#ifndef HRESULT_FROM_WIN32
#define HRESULT_FROM_WIN32(x) ((HRESULT)(x) <= 0 ? ((HRESULT)(x)) : ((HRESULT)(((x) & 0x0000FFFF) | (7 << 16) | 0x80000000)))
#endif
#ifndef ERROR_FILE_EXISTS
#define ERROR_FILE_EXISTS 80
#endif

/* platform/linux/win32_host.c: a Windows or Linux path -> the Linux path. */
extern char *w32_path_resolve_w(const wchar_t *in, char *out, size_t size);

/* ---- Blobs --------------------------------------------------------------------------------------------------- */
typedef struct {
    ID3D10Blob iface;
    atomic_uint refs;
    void *data;
    size_t size;
} Blob;

static HRESULT STDMETHODCALLTYPE blob_qi(ID3D10Blob *b, REFIID iid, void **out)
{
    (void)b; (void)iid;
    if (out) *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE blob_addref(ID3D10Blob *b) { return atomic_fetch_add(&((Blob *)b)->refs, 1) + 1; }
static ULONG STDMETHODCALLTYPE blob_release(ID3D10Blob *b)
{
    Blob *o = (Blob *)b;
    ULONG n = atomic_fetch_sub(&o->refs, 1) - 1;
    if (!n) { free(o->data); free(o); }
    return n;
}
static void *STDMETHODCALLTYPE blob_ptr(ID3D10Blob *b) { return ((Blob *)b)->data; }
static SIZE_T STDMETHODCALLTYPE blob_size(ID3D10Blob *b) { return ((Blob *)b)->size; }

static ID3D10Blob *blob_new(const void *p, size_t n)
{
    static struct ID3D10BlobVtbl vt = { blob_qi, blob_addref, blob_release, blob_ptr, blob_size };
    Blob *o = calloc(1, sizeof *o);
    if (!o || !(o->data = malloc(n ? n : 1))) { free(o); return NULL; }
    if (p) memcpy(o->data, p, n);
    else memset(o->data, 0, n ? n : 1);
    o->size = n;
    o->iface.lpVtbl = &vt;
    atomic_init(&o->refs, 1);
    return &o->iface;
}

HRESULT WINAPI D3DCreateBlob(SIZE_T size, ID3DBlob **out)
{
    if (!out) return E_INVALIDARG;
    *out = blob_new(NULL, size);
    return *out ? S_OK : E_OUTOFMEMORY;
}

HRESULT WINAPI D3DReadFileToBlob(const WCHAR *path, ID3DBlob **out)
{
    char p[4096];
    FILE *f;
    long n;
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!path || !w32_path_resolve_w(path, p, sizeof p)) return E_INVALIDARG;
    if (!(f = fopen(p, "rb"))) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return E_FAIL; }
    *out = blob_new(NULL, (size_t)n);
    if (!*out) { fclose(f); return E_OUTOFMEMORY; }
    if (fread(((Blob *)*out)->data, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        ID3D10Blob_Release(*out);
        *out = NULL;
        return E_FAIL;
    }
    fclose(f);
    return S_OK;
}

HRESULT WINAPI D3DWriteBlobToFile(ID3DBlob *blob, const WCHAR *path, BOOL overwrite)
{
    char p[4096];
    FILE *f;
    size_t n;
    if (!blob || !path || !w32_path_resolve_w(path, p, sizeof p)) return E_INVALIDARG;
    if (!overwrite && (f = fopen(p, "rb"))) { fclose(f); return HRESULT_FROM_WIN32(ERROR_FILE_EXISTS); }
    if (!(f = fopen(p, "wb"))) return E_FAIL;
    n = fwrite(ID3D10Blob_GetBufferPointer(blob), 1, ID3D10Blob_GetBufferSize(blob), f);
    if (fclose(f) || n != ID3D10Blob_GetBufferSize(blob)) return E_FAIL;
    return S_OK;
}

/* ---- D3DCompile ---------------------------------------------------------------------------------------------- */
HRESULT WINAPI D3DCompile(LPCVOID src, SIZE_T size, LPCSTR name, const D3D_SHADER_MACRO *defs,
                          ID3DInclude *inc, LPCSTR entry, LPCSTR target, UINT flags1, UINT flags2,
                          ID3DBlob **out, ID3DBlob **errs)
{
    struct vkd3d_shader_preprocess_info pp = { .type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO };
    struct vkd3d_shader_hlsl_source_info hi = { .type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO };
    struct vkd3d_shader_compile_info ci = { .type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO };
    static const struct vkd3d_shader_compile_option opts[] = {
        { VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_2 },
    };
    struct vkd3d_shader_code code = { 0 };
    char *msg = NULL;
    int r;

    (void)inc; (void)flags1; (void)flags2;
    if (out) *out = NULL;
    if (errs) *errs = NULL;
    if (defs) {
        pp.macros = (const struct vkd3d_shader_macro *)defs;    /* same {name, value} layout */
        while (defs[pp.macro_count].Name)
            pp.macro_count++;
    }
    hi.next = &pp;
    hi.entry_point = entry;
    hi.profile = target;
    ci.next = &hi;
    ci.source.code = src;
    ci.source.size = size;
    ci.source_type = VKD3D_SHADER_SOURCE_HLSL;
    ci.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
    ci.options = opts;
    ci.option_count = 1;
    ci.log_level = VKD3D_SHADER_LOG_ERROR;
    ci.source_name = name;
    r = vkd3d_shader_compile(&ci, &code, &msg);
    if (r < 0) {
        /* Callers often drop the error blob (the game's shader workers do): the first failures of a run say why here.
         * RECOMP_SHADER_FAIL_DUMP=<folder> has the game write the sources. */
        static atomic_int logged;
        if (atomic_fetch_add(&logged, 1) < 8) {
            const char *m = msg && *msg ? msg : "(no message)";
            fprintf(stderr, "[D3DCOMPILE] vkd3d-shader failed (%d) on %s %s: %.600s%s", r, target ? target : "?",
                    entry ? entry : "?", m, m[strlen(m) - 1] == '\n' ? "" : "\n");
        }
    }
    if (msg) {
        if (errs && *msg) *errs = blob_new(msg, strlen(msg) + 1);
        vkd3d_shader_free_messages(msg);
    }
    if (r < 0)
        return r == VKD3D_ERROR_OUT_OF_MEMORY ? E_OUTOFMEMORY : E_FAIL;
    if (out) *out = blob_new(code.code, code.size);
    vkd3d_shader_free_shader_code(&code);
    return S_OK;
}

/* ---- D3DReflect: the container's program version and signatures ----------------------------------------------- */
#define TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

typedef struct {
    ID3D11ShaderReflection iface;
    atomic_uint refs;
    void *data;                                   /* a copy of the container: names point into it */
    D3D11_SHADER_DESC desc;
    D3D11_SIGNATURE_PARAMETER_DESC *in, *out;
    UINT nin, nout;
} Reflection;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ISGN/OSGN (24-byte elements), ISG1/OSG1 (32 bytes, with stream and minimum precision), OSG5 (28, with stream). */
static int parse_signature(const uint8_t *chunk, uint32_t size, uint32_t tag, D3D11_SIGNATURE_PARAMETER_DESC **out, UINT *count)
{
    uint32_t n, i, stride = (tag == TAG('I','S','G','1') || tag == TAG('O','S','G','1')) ? 32
                          : tag == TAG('O','S','G','5') ? 28 : 24;
    int has_stream = stride != 24;
    if (size < 8) return 0;
    n = rd32(chunk);
    if (n > 1024 || 8 + (uint64_t)n * stride > size) return 0;
    *out = calloc(n ? n : 1, sizeof **out);
    if (!*out) return 0;
    for (i = 0; i < n; i++) {
        const uint8_t *e = chunk + 8 + i * stride;
        D3D11_SIGNATURE_PARAMETER_DESC *d = &(*out)[i];
        uint32_t name;
        if (has_stream) { d->Stream = rd32(e); e += 4; }
        name = rd32(e);
        d->SemanticName = name < size ? (const char *)chunk + name : "";
        d->SemanticIndex = rd32(e + 4);
        d->SystemValueType = (D3D_NAME)rd32(e + 8);
        d->ComponentType = (D3D_REGISTER_COMPONENT_TYPE)rd32(e + 12);
        d->Register = rd32(e + 16);
        d->Mask = e[20];
        d->ReadWriteMask = e[21];
    }
    *count = n;
    return 1;
}

#define R(This) ((Reflection *)(This))
static HRESULT STDMETHODCALLTYPE r_qi(ID3D11ShaderReflection *t, REFIID iid, void **out)
{
    (void)iid;
    if (!out) return E_POINTER;
    *out = t;
    atomic_fetch_add(&R(t)->refs, 1);
    return S_OK;
}
static ULONG STDMETHODCALLTYPE r_addref(ID3D11ShaderReflection *t) { return atomic_fetch_add(&R(t)->refs, 1) + 1; }
static ULONG STDMETHODCALLTYPE r_release(ID3D11ShaderReflection *t)
{
    Reflection *r = R(t);
    ULONG n = atomic_fetch_sub(&r->refs, 1) - 1;
    if (!n) { free(r->in); free(r->out); free(r->data); free(r); }
    return n;
}
static HRESULT STDMETHODCALLTYPE r_desc(ID3D11ShaderReflection *t, D3D11_SHADER_DESC *d)
{
    if (!d) return E_INVALIDARG;
    *d = R(t)->desc;
    return S_OK;
}
static ID3D11ShaderReflectionConstantBuffer *STDMETHODCALLTYPE r_cb_index(ID3D11ShaderReflection *t, UINT i) { (void)t; (void)i; return NULL; }
static ID3D11ShaderReflectionConstantBuffer *STDMETHODCALLTYPE r_cb_name(ID3D11ShaderReflection *t, const char *n) { (void)t; (void)n; return NULL; }
static HRESULT STDMETHODCALLTYPE r_binding(ID3D11ShaderReflection *t, UINT i, D3D11_SHADER_INPUT_BIND_DESC *d) { (void)t; (void)i; (void)d; return E_INVALIDARG; }
static HRESULT STDMETHODCALLTYPE r_in(ID3D11ShaderReflection *t, UINT i, D3D11_SIGNATURE_PARAMETER_DESC *d)
{
    if (!d || i >= R(t)->nin) return E_INVALIDARG;
    *d = R(t)->in[i];
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE r_out(ID3D11ShaderReflection *t, UINT i, D3D11_SIGNATURE_PARAMETER_DESC *d)
{
    if (!d || i >= R(t)->nout) return E_INVALIDARG;
    *d = R(t)->out[i];
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE r_patch(ID3D11ShaderReflection *t, UINT i, D3D11_SIGNATURE_PARAMETER_DESC *d) { (void)t; (void)i; (void)d; return E_INVALIDARG; }
static ID3D11ShaderReflectionVariable *STDMETHODCALLTYPE r_var(ID3D11ShaderReflection *t, const char *n) { (void)t; (void)n; return NULL; }
static HRESULT STDMETHODCALLTYPE r_binding_name(ID3D11ShaderReflection *t, const char *n, D3D11_SHADER_INPUT_BIND_DESC *d) { (void)t; (void)n; (void)d; return E_INVALIDARG; }
static UINT STDMETHODCALLTYPE r_zero(ID3D11ShaderReflection *t) { (void)t; return 0; }
static D3D_PRIMITIVE STDMETHODCALLTYPE r_gs_prim(ID3D11ShaderReflection *t) { (void)t; return D3D_PRIMITIVE_UNDEFINED; }
static WINBOOL STDMETHODCALLTYPE r_sample_freq(ID3D11ShaderReflection *t) { (void)t; return FALSE; }
static HRESULT STDMETHODCALLTYPE r_min_level(ID3D11ShaderReflection *t, enum D3D_FEATURE_LEVEL *l)
{
    (void)t;
    if (l) *l = D3D_FEATURE_LEVEL_11_0;
    return S_OK;
}
static UINT STDMETHODCALLTYPE r_group(ID3D11ShaderReflection *t, UINT *x, UINT *y, UINT *z)
{
    (void)t;
    if (x) *x = 0;
    if (y) *y = 0;
    if (z) *z = 0;
    return 0;
}
static UINT64 STDMETHODCALLTYPE r_flags(ID3D11ShaderReflection *t) { (void)t; return 0; }

static ID3D11ShaderReflectionVtbl s_reflection_vtbl = {
    .QueryInterface = r_qi, .AddRef = r_addref, .Release = r_release, .GetDesc = r_desc,
    .GetConstantBufferByIndex = r_cb_index, .GetConstantBufferByName = r_cb_name, .GetResourceBindingDesc = r_binding,
    .GetInputParameterDesc = r_in, .GetOutputParameterDesc = r_out, .GetPatchConstantParameterDesc = r_patch,
    .GetVariableByName = r_var, .GetResourceBindingDescByName = r_binding_name, .GetMovInstructionCount = r_zero,
    .GetMovcInstructionCount = r_zero, .GetConversionInstructionCount = r_zero, .GetBitwiseInstructionCount = r_zero,
    .GetGSInputPrimitive = r_gs_prim, .IsSampleFrequencyShader = r_sample_freq, .GetNumInterfaceSlots = r_zero,
    .GetMinFeatureLevel = r_min_level, .GetThreadGroupSize = r_group, .GetRequiresFlags = r_flags,
};

HRESULT WINAPI D3DReflect(const void *data, SIZE_T size, REFIID riid, void **out)
{
    const uint8_t *p = (const uint8_t *)data;
    Reflection *r;
    uint32_t chunks, i;
    int have_program = 0;
    (void)riid;
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (!data || size < 32 || rd32(p) != TAG('D','X','B','C') || rd32(p + 24) > size) return E_INVALIDARG;
    chunks = rd32(p + 28);
    if (chunks > 64 || 32 + (uint64_t)chunks * 4 > size) return E_INVALIDARG;
    r = calloc(1, sizeof *r);
    if (!r || !(r->data = malloc(size))) { free(r); return E_OUTOFMEMORY; }
    memcpy(r->data, data, size);
    p = (const uint8_t *)r->data;
    r->iface.lpVtbl = &s_reflection_vtbl;
    atomic_init(&r->refs, 1);
    r->desc.Creator = "vkd3d-shader";
    for (i = 0; i < chunks; i++) {
        uint32_t off = rd32(p + 32 + i * 4), tag, len;
        if ((uint64_t)off + 8 > size) continue;
        tag = rd32(p + off);
        len = rd32(p + off + 4);
        if ((uint64_t)off + 8 + len > size) continue;
        if ((tag == TAG('S','H','D','R') || tag == TAG('S','H','E','X')) && len >= 4) {
            /* The program token is D3D11_SHVER's layout: type << 16 | major << 4 | minor. */
            r->desc.Version = rd32(p + off + 8);
            have_program = 1;
        } else if (tag == TAG('I','S','G','N') || tag == TAG('I','S','G','1')) {
            if (parse_signature(p + off + 8, len, tag, &r->in, &r->nin)) r->desc.InputParameters = r->nin;
        } else if (tag == TAG('O','S','G','N') || tag == TAG('O','S','G','1') || tag == TAG('O','S','G','5')) {
            if (parse_signature(p + off + 8, len, tag, &r->out, &r->nout)) r->desc.OutputParameters = r->nout;
        }
    }
    if (!have_program) { r_release(&r->iface); return E_INVALIDARG; }
    *out = &r->iface;
    return S_OK;
}
