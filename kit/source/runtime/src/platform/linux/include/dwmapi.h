/* <dwmapi.h> on Linux: no desktop window manager to ask; composition reports off and blur-behind does nothing. */
#ifndef MA2_LINUX_DWMAPI_H
#define MA2_LINUX_DWMAPI_H
#include <windows.h>
#define DWM_BB_ENABLE                0x00000001u
#define DWM_BB_BLURREGION            0x00000002u
#define DWM_BB_TRANSITIONONMAXIMIZED 0x00000004u
typedef struct _DWM_BLURBEHIND { DWORD dwFlags; BOOL fEnable; HRGN hRgnBlur; BOOL fTransitionOnMaximized; } DWM_BLURBEHIND;
static inline HRESULT DwmIsCompositionEnabled(BOOL *enabled) { if (enabled) *enabled = FALSE; return S_OK; }
static inline HRESULT DwmGetColorizationColor(DWORD *color, BOOL *opaque)
{ if (color) *color = 0; if (opaque) *opaque = TRUE; return E_NOTIMPL; }
static inline HRESULT DwmEnableBlurBehindWindow(HWND w, const DWM_BLURBEHIND *bb) { (void)w; (void)bb; return E_NOTIMPL; }
static inline HRESULT DwmFlush(void) { return S_OK; }
static inline HRESULT DwmSetWindowAttribute(HWND w, DWORD a, LPCVOID v, DWORD n) { (void)w; (void)a; (void)v; (void)n; return E_NOTIMPL; }
static inline HRESULT DwmGetWindowAttribute(HWND w, DWORD a, PVOID v, DWORD n) { (void)w; (void)a; (void)v; (void)n; return E_NOTIMPL; }
#endif
