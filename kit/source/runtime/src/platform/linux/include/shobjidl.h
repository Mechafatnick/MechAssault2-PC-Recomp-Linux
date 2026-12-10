/* <shobjidl.h> on Linux: the shell's Common Item Dialog (IFileOpenDialog / IFileSaveDialog, IShellItem) for C++ code,
 * shown with the desktop's own file picker through w32_file_dialog (win32_host_window.c, SDL3). What the Scenario
 * Editor uses of it: file types (the first one filters), options (FOS_PICKFOLDERS, FOS_OVERWRITEPROMPT, ...), the start
 * folder, the file name, Show and the result's file-system path. The other methods succeed and change nothing. */
#pragma once
#include <windows.h>
#include <unknwn.h>
#ifdef __cplusplus
#include <atomic>
#include <cwchar>
#include <string>

typedef struct _COMDLG_FILTERSPEC { LPCWSTR pszName; LPCWSTR pszSpec; } COMDLG_FILTERSPEC;
typedef enum _SIGDN { SIGDN_NORMALDISPLAY = 0, SIGDN_FILESYSPATH = (int)0x80058000 } SIGDN;
typedef DWORD SFGAOF;
typedef enum _FDAP { FDAP_BOTTOM = 0, FDAP_TOP = 1 } FDAP;
enum {
    FOS_OVERWRITEPROMPT = 0x2, FOS_STRICTFILETYPES = 0x4, FOS_NOCHANGEDIR = 0x8, FOS_PICKFOLDERS = 0x20,
    FOS_FORCEFILESYSTEM = 0x40, FOS_ALLNONSTORAGEITEMS = 0x80, FOS_NOVALIDATE = 0x100, FOS_ALLOWMULTISELECT = 0x200,
    FOS_PATHMUSTEXIST = 0x800, FOS_FILEMUSTEXIST = 0x1000, FOS_CREATEPROMPT = 0x2000, FOS_NOREADONLYRETURN = 0x8000,
    FOS_DONTADDTORECENT = 0x2000000, FOS_FORCESHOWHIDDEN = 0x10000000
};
#ifndef ERROR_CANCELLED
#define ERROR_CANCELLED 1223u
#endif

struct IShellItem : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE BindToHandler(void *bc, REFGUID bhid, REFIID riid, void **ppv) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParent(IShellItem **ppsi) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDisplayName(SIGDN sigdn, LPWSTR *name) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAttributes(SFGAOF mask, SFGAOF *attribs) = 0;
    virtual HRESULT STDMETHODCALLTYPE Compare(IShellItem *psi, DWORD hint, int *order) = 0;
};
struct IShellItemArray;
struct IFileDialogEvents;
struct IShellItemFilter;
struct IModalWindow : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Show(HWND owner) = 0;
};
struct IFileDialog : public IModalWindow {
    virtual HRESULT STDMETHODCALLTYPE SetFileTypes(UINT count, const COMDLG_FILTERSPEC *types) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFileTypeIndex(UINT index) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFileTypeIndex(UINT *index) = 0;
    virtual HRESULT STDMETHODCALLTYPE Advise(IFileDialogEvents *events, DWORD *cookie) = 0;
    virtual HRESULT STDMETHODCALLTYPE Unadvise(DWORD cookie) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOptions(DWORD fos) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetOptions(DWORD *fos) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultFolder(IShellItem *psi) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFolder(IShellItem *psi) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFolder(IShellItem **ppsi) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSelection(IShellItem **ppsi) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFileName(LPCWSTR name) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFileName(LPWSTR *name) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTitle(LPCWSTR title) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOkButtonLabel(LPCWSTR text) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFileNameLabel(LPCWSTR label) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResult(IShellItem **ppsi) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddPlace(IShellItem *psi, FDAP fdap) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultExtension(LPCWSTR ext) = 0;
    virtual HRESULT STDMETHODCALLTYPE Close(HRESULT hr) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetClientGuid(REFGUID guid) = 0;
    virtual HRESULT STDMETHODCALLTYPE ClearClientData() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFilter(IShellItemFilter *filter) = 0;
};
struct IFileOpenDialog : public IFileDialog {
    virtual HRESULT STDMETHODCALLTYPE GetResults(IShellItemArray **ppenum) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSelectedItems(IShellItemArray **ppsai) = 0;
};
DECLARE_UUIDOF_HELPER(IShellItem, 0x43826d1e, 0xe718, 0x42ee, 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe)
DECLARE_UUIDOF_HELPER(IModalWindow, 0xb4db1657, 0x70d7, 0x485e, 0x8e, 0x3e, 0x6f, 0xcb, 0x5a, 0x5c, 0x18, 0x02)
DECLARE_UUIDOF_HELPER(IFileDialog, 0x42f85136, 0xdb7e, 0x439c, 0x85, 0xf1, 0xe4, 0x07, 0x5d, 0x13, 0x5f, 0xc8)
DECLARE_UUIDOF_HELPER(IFileOpenDialog, 0xd57c7288, 0xd4ad, 0x4768, 0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60)
static const CLSID CLSID_FileOpenDialog = {0xDC1C5A9C, 0xE88A, 0x4dde, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
static const CLSID CLSID_FileSaveDialog = {0xC0B4E2F3, 0xBA21, 0x4773, {0x8D, 0xBA, 0x33, 0x5E, 0xC9, 0x46, 0xEB, 0x8B}};

namespace ma2_shell {
inline bool same(const GUID &a, const GUID &b) { return memcmp(&a, &b, sizeof a) == 0; }
inline LPWSTR co_copy(const std::wstring &s) {
    LPWSTR p = static_cast<LPWSTR>(CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t)));
    if (p) wmemcpy(p, s.c_str(), s.size() + 1);
    return p;
}

template <class Base> struct Unknown : public Base {
    std::atomic<ULONG> refs{1};
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    virtual ~Unknown() = default;
};

struct Item final : Unknown<IShellItem> {
    std::wstring path;
    explicit Item(std::wstring p) : path(std::move(p)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override {
        if (!out) return E_POINTER;
        if (same(riid, __uuidof(IUnknown)) || same(riid, __uuidof(IShellItem))) { *out = static_cast<IShellItem *>(this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE BindToHandler(void *, REFGUID, REFIID, void **ppv) override { if (ppv) *ppv = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetParent(IShellItem **ppsi) override {
        size_t cut = path.find_last_of(L"\\/");
        if (!ppsi) return E_POINTER;
        *ppsi = cut == std::wstring::npos ? nullptr : new Item(path.substr(0, cut));
        return *ppsi ? S_OK : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE GetDisplayName(SIGDN, LPWSTR *name) override {
        if (!name) return E_POINTER;
        *name = co_copy(path);
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetAttributes(SFGAOF, SFGAOF *a) override { if (a) *a = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Compare(IShellItem *psi, DWORD, int *order) override {
        Item *o = static_cast<Item *>(psi);
        int r = o ? path.compare(o->path) : 1;
        if (order) *order = r;
        return r ? S_FALSE : S_OK;
    }
};

struct FileDialog final : Unknown<IFileOpenDialog> {
    bool save;
    DWORD options = FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    std::wstring folder, name, filter_name, filter_spec, result;
    explicit FileDialog(bool s) : save(s) { if (save) options |= FOS_OVERWRITEPROMPT; else options |= FOS_FILEMUSTEXIST; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override {
        if (!out) return E_POINTER;
        if (same(riid, __uuidof(IUnknown)) || same(riid, __uuidof(IModalWindow)) || same(riid, __uuidof(IFileDialog))
            || same(riid, __uuidof(IFileOpenDialog))) {
            *out = static_cast<IFileOpenDialog *>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE Show(HWND owner) override {
        wchar_t got[MAX_PATH * 4];
        int kind = (options & FOS_PICKFOLDERS) ? 2 : save ? 1 : 0;
        if (!w32_file_dialog(kind, owner, folder.empty() ? nullptr : folder.c_str(), name.empty() ? nullptr : name.c_str(),
                             filter_name.empty() ? nullptr : filter_name.c_str(), filter_spec.empty() ? nullptr : filter_spec.c_str(),
                             got, DWORD(sizeof got / sizeof got[0])))
            return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        result = got;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFileTypes(UINT count, const COMDLG_FILTERSPEC *types) override {
        if (count && types) { filter_name = types[0].pszName ? types[0].pszName : L""; filter_spec = types[0].pszSpec ? types[0].pszSpec : L""; }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFileTypeIndex(UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetFileTypeIndex(UINT *i) override { if (i) *i = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE Advise(IFileDialogEvents *, DWORD *cookie) override { if (cookie) *cookie = 0; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Unadvise(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetOptions(DWORD fos) override { options = fos; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetOptions(DWORD *fos) override { if (!fos) return E_POINTER; *fos = options; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetDefaultFolder(IShellItem *psi) override { if (folder.empty()) return SetFolder(psi); return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFolder(IShellItem *psi) override { if (psi) folder = static_cast<Item *>(psi)->path; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetFolder(IShellItem **ppsi) override { if (!ppsi) return E_POINTER; *ppsi = new Item(folder); return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCurrentSelection(IShellItem **ppsi) override { return GetResult(ppsi); }
    HRESULT STDMETHODCALLTYPE SetFileName(LPCWSTR n) override { name = n ? n : L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetFileName(LPWSTR *n) override { if (!n) return E_POINTER; *n = co_copy(name); return S_OK; }
    HRESULT STDMETHODCALLTYPE SetTitle(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetOkButtonLabel(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFileNameLabel(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetResult(IShellItem **ppsi) override {
        if (!ppsi) return E_POINTER;
        *ppsi = result.empty() ? nullptr : new Item(result);
        return *ppsi ? S_OK : E_UNEXPECTED;
    }
    HRESULT STDMETHODCALLTYPE AddPlace(IShellItem *, FDAP) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetDefaultExtension(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Close(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetClientGuid(REFGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ClearClientData() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetFilter(IShellItemFilter *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetResults(IShellItemArray **pp) override { if (pp) *pp = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetSelectedItems(IShellItemArray **pp) override { if (pp) *pp = nullptr; return E_NOTIMPL; }
};

/* CoCreateInstance for the two dialogs; any other class goes to the platform's CoCreateInstance. */
inline HRESULT CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID riid, LPVOID *out) {
    if (same(clsid, CLSID_FileOpenDialog) || same(clsid, CLSID_FileSaveDialog)) {
        if (!out) return E_POINTER;
        FileDialog *d = new FileDialog(same(clsid, CLSID_FileSaveDialog));
        HRESULT hr = d->QueryInterface(riid, out);
        d->Release();
        return hr;
    }
    return ::CoCreateInstance(clsid, outer, ctx, riid, out);
}
}  // namespace ma2_shell
#define CoCreateInstance ma2_shell::CoCreateInstance

inline HRESULT SHCreateItemFromParsingName(PCWSTR path, void *bc, REFIID riid, void **ppv) {
    (void)bc;
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!path || !*path) return E_INVALIDARG;
    auto *it = new ma2_shell::Item(path);
    HRESULT hr = it->QueryInterface(riid, ppv);
    it->Release();
    return hr;
}
#endif
