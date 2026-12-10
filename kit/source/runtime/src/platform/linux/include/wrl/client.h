/* <wrl/client.h> on Linux: Microsoft::WRL::ComPtr, the reference-counting pointer for COM objects (DXVK's are). */
#ifndef MA2_LINUX_WRL_CLIENT_H
#define MA2_LINUX_WRL_CLIENT_H
#include <windows.h>
#include <unknwn.h>
#include <utility>

namespace Microsoft { namespace WRL {
template <typename T> class ComPtr;
/* What &ptr gives: usable as T** (an out parameter, released first), void** and ComPtr<T>* (As). */
template <typename T> class ComPtrRef {
public:
    explicit ComPtrRef(ComPtr<T> *p) : p_(p) {}
    operator T **() { return p_->ReleaseAndGetAddressOf(); }
    operator void **() { return reinterpret_cast<void **>(p_->ReleaseAndGetAddressOf()); }
    operator ComPtr<T> *() { *p_ = nullptr; return p_; }
    T *operator*() { return p_->Get(); }
private:
    ComPtr<T> *p_;
};
template <typename T> class ComPtr {
public:
    typedef T InterfaceType;
    ComPtr() : p_(nullptr) {}
    ComPtr(std::nullptr_t) : p_(nullptr) {}
    template <typename U> ComPtr(U *p) : p_(p) { if (p_) p_->AddRef(); }
    ComPtr(const ComPtr &o) : p_(o.p_) { if (p_) p_->AddRef(); }
    template <typename U> ComPtr(const ComPtr<U> &o) : p_(o.Get()) { if (p_) p_->AddRef(); }
    ComPtr(ComPtr &&o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    ~ComPtr() { InternalRelease(); }
    ComPtr &operator=(std::nullptr_t) { InternalRelease(); return *this; }
    ComPtr &operator=(T *p) { if (p_ != p) { ComPtr(p).Swap(*this); } return *this; }
    ComPtr &operator=(const ComPtr &o) { if (p_ != o.p_) { ComPtr(o).Swap(*this); } return *this; }
    ComPtr &operator=(ComPtr &&o) noexcept { ComPtr(static_cast<ComPtr &&>(o)).Swap(*this); return *this; }
    void Swap(ComPtr &o) { T *t = p_; p_ = o.p_; o.p_ = t; }
    T *Get() const { return p_; }
    T *operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    T **GetAddressOf() { return &p_; }
    T *const *GetAddressOf() const { return &p_; }
    T **ReleaseAndGetAddressOf() { InternalRelease(); return &p_; }
    ComPtrRef<T> operator&() { return ComPtrRef<T>(this); }
    T *Detach() { T *t = p_; p_ = nullptr; return t; }
    void Attach(T *p) { InternalRelease(); p_ = p; }
    unsigned long Reset() { return InternalRelease(); }
    template <typename U> HRESULT As(ComPtr<U> *out) const
    {
        if (!p_) return E_POINTER;
        return p_->QueryInterface(__uuidof(U), reinterpret_cast<void **>(out->ReleaseAndGetAddressOf()));
    }
    template <typename U> HRESULT As(ComPtrRef<U> out) const { return As(static_cast<ComPtr<U> *>(out)); }
    HRESULT CopyTo(T **out) const { if (p_) p_->AddRef(); *out = p_; return S_OK; }
private:
    unsigned long InternalRelease() { unsigned long r = 0; T *t = p_; if (t) { p_ = nullptr; r = t->Release(); } return r; }
    T *p_;
};
template <typename T, typename U> bool operator==(const ComPtr<T> &a, const ComPtr<U> &b) { return a.Get() == b.Get(); }
template <typename T> bool operator==(const ComPtr<T> &a, std::nullptr_t) { return a.Get() == nullptr; }
template <typename T> bool operator!=(const ComPtr<T> &a, std::nullptr_t) { return a.Get() != nullptr; }
} }
#endif
