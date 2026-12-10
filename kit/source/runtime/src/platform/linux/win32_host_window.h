/* win32_host_window.h -- the window, keyboard, mouse and gamepad API of Windows, on SDL3 (win32_host_window.c).
 *
 * The game's window code is the Windows code: it registers a class, creates a window, pumps messages and handles
 * WM_KEYDOWN, WM_INPUT and the rest in its window procedure. Here an HWND is the SDL_Window itself -- what DXVK's
 * native build takes as a window -- and SDL's events arrive as those same messages. */
#ifndef MA2_WIN32_HOST_WINDOW_H
#define MA2_WIN32_HOST_WINDOW_H
#if !defined(_WIN32)

#ifdef __cplusplus
extern "C" {
#endif

typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef void *HBRUSH, *HGDIOBJ, *HFONT, *HMONITOR, *HKL, *HRAWINPUT, *HWINEVENTHOOK, *HPEN, *HRGN, *HPALETTE;
typedef int ATOM_;
typedef WORD ATOM;
typedef struct tagPOINTS { SHORT x, y; } POINTS;

typedef struct tagMSG {
    HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt;
} MSG, *PMSG, *LPMSG;

/* ---- Classes and windows ------------------------------------------------------------------------------------- */
typedef struct tagWNDCLASSA {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName;
} WNDCLASSA, *LPWNDCLASSA;
typedef struct tagWNDCLASSW {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCWSTR lpszMenuName, lpszClassName;
} WNDCLASSW, *LPWNDCLASSW;
typedef struct tagWNDCLASSEXA {
    UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon;
    HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName; HICON hIconSm;
} WNDCLASSEXA;
typedef struct tagWNDCLASSEXW {
    UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon;
    HCURSOR hCursor; HBRUSH hbrBackground; LPCWSTR lpszMenuName, lpszClassName; HICON hIconSm;
} WNDCLASSEXW;
typedef struct tagCREATESTRUCTA {
    LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style;
    LPCSTR lpszName, lpszClass; DWORD dwExStyle;
} CREATESTRUCTA;
typedef struct tagMINMAXINFO {
    POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize;
} MINMAXINFO, *PMINMAXINFO, *LPMINMAXINFO;
typedef struct tagWINDOWPLACEMENT {
    UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition;
} WINDOWPLACEMENT, *PWINDOWPLACEMENT;
typedef struct tagTRACKMOUSEEVENT { DWORD cbSize, dwFlags; HWND hwndTrack; DWORD dwHoverTime; } TRACKMOUSEEVENT, *LPTRACKMOUSEEVENT;

#define CS_VREDRAW   0x0001u
#define CS_HREDRAW   0x0002u
#define CS_HCR       (CS_VREDRAW | CS_HREDRAW)
#define CS_DBLCLKS   0x0008u
#define CS_OWNDC     0x0020u
#define CW_USEDEFAULT ((int)0x80000000)

#define WS_OVERLAPPED    0x00000000L
#define WS_POPUP         0x80000000L
#define WS_CHILD         0x40000000L
#define WS_MINIMIZE      0x20000000L
#define WS_VISIBLE       0x10000000L
#define WS_DISABLED      0x08000000L
#define WS_CLIPSIBLINGS  0x04000000L
#define WS_CLIPCHILDREN  0x02000000L
#define WS_MAXIMIZE      0x01000000L
#define WS_CAPTION       0x00C00000L
#define WS_BORDER        0x00800000L
#define WS_DLGFRAME      0x00400000L
#define WS_SYSMENU       0x00080000L
#define WS_THICKFRAME    0x00040000L
#define WS_MINIMIZEBOX   0x00020000L
#define WS_MAXIMIZEBOX   0x00010000L
#define WS_OVERLAPPEDWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_POPUPWINDOW   (WS_POPUP | WS_BORDER | WS_SYSMENU)
#define WS_EX_TOPMOST    0x00000008L
#define WS_EX_APPWINDOW  0x00040000L
#define WS_EX_TOOLWINDOW 0x00000080L
#define WS_EX_NOACTIVATE 0x08000000L
#define WS_EX_LAYERED    0x00080000L
#define WS_EX_TRANSPARENT 0x00000020L

#define GWL_WNDPROC     (-4)
#define GWLP_WNDPROC    (-4)
#define GWLP_HINSTANCE  (-6)
#define GWLP_HWNDPARENT (-8)
#define GWL_STYLE       (-16)
#define GWL_EXSTYLE     (-20)
#define GWL_USERDATA    (-21)
#define GWLP_USERDATA   (-21)
#define GWLP_ID         (-12)

#define SWP_NOSIZE       0x0001u
#define SWP_NOMOVE       0x0002u
#define SWP_NOZORDER     0x0004u
#define SWP_NOREDRAW     0x0008u
#define SWP_NOACTIVATE   0x0010u
#define SWP_FRAMECHANGED 0x0020u
#define SWP_SHOWWINDOW   0x0040u
#define SWP_HIDEWINDOW   0x0080u
#define SWP_NOCOPYBITS   0x0100u
#define SWP_NOOWNERZORDER 0x0200u
#define SWP_NOSENDCHANGING 0x0400u
#define SWP_ASYNCWINDOWPOS 0x4000u
#define HWND_TOP        ((HWND)0)
#define HWND_BOTTOM     ((HWND)1)
#define HWND_TOPMOST    ((HWND)-1)
#define HWND_NOTOPMOST  ((HWND)-2)
#define HWND_MESSAGE    ((HWND)-3)
#define HWND_DESKTOP    ((HWND)0)

#define SIZE_RESTORED   0
#define SIZE_MINIMIZED  1
#define SIZE_MAXIMIZED  2
#define WA_INACTIVE     0
#define WA_ACTIVE       1
#define WA_CLICKACTIVE  2
#define SC_KEYMENU      0xF100
#define SC_CLOSE        0xF060
#define SC_MINIMIZE     0xF020
#define SC_MAXIMIZE     0xF030
#define SC_RESTORE      0xF120
#define SC_SCREENSAVE   0xF140
#define SC_MONITORPOWER 0xF170
#define HTCLIENT        1

#define WM_NULL           0x0000
#define WM_CREATE         0x0001
#define WM_DESTROY        0x0002
#define WM_MOVE           0x0003
#define WM_SIZE           0x0005
#define WM_ACTIVATE       0x0006
#define WM_SETFOCUS       0x0007
#define WM_KILLFOCUS      0x0008
#define WM_ENABLE         0x000A
#define WM_SETTEXT        0x000C
#define WM_PAINT          0x000F
#define WM_CLOSE          0x0010
#define WM_QUIT           0x0012
#define WM_ERASEBKGND     0x0014
#define WM_SHOWWINDOW     0x0018
#define WM_ACTIVATEAPP    0x001C
#define WM_SETCURSOR      0x0020
#define WM_GETMINMAXINFO  0x0024
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_NCCREATE       0x0081
#define WM_NCDESTROY      0x0082
#define WM_NCHITTEST      0x0084
#define WM_NCMOUSEMOVE    0x00A0
#define WM_INPUT_DEVICE_CHANGE 0x00FE
#define WM_INPUT          0x00FF
#define WM_KEYFIRST       0x0100
#define WM_KEYDOWN        0x0100
#define WM_KEYUP          0x0101
#define WM_CHAR           0x0102
#define WM_DEADCHAR       0x0103
#define WM_SYSKEYDOWN     0x0104
#define WM_SYSKEYUP       0x0105
#define WM_SYSCHAR        0x0106
#define WM_UNICHAR        0x0109
#define WM_KEYLAST        0x0109
#define WM_SYSCOMMAND     0x0112
#define WM_TIMER          0x0113
#define WM_MOUSEFIRST     0x0200
#define WM_MOUSEMOVE      0x0200
#define WM_LBUTTONDOWN    0x0201
#define WM_LBUTTONUP      0x0202
#define WM_LBUTTONDBLCLK  0x0203
#define WM_RBUTTONDOWN    0x0204
#define WM_RBUTTONUP      0x0205
#define WM_RBUTTONDBLCLK  0x0206
#define WM_MBUTTONDOWN    0x0207
#define WM_MBUTTONUP      0x0208
#define WM_MBUTTONDBLCLK  0x0209
#define WM_MOUSEWHEEL     0x020A
#define WM_XBUTTONDOWN    0x020B
#define WM_XBUTTONUP      0x020C
#define WM_XBUTTONDBLCLK  0x020D
#define WM_MOUSEHWHEEL    0x020E
#define WM_MOUSELAST      0x020E
#define WM_CAPTURECHANGED 0x0215
#define WM_DEVICECHANGE   0x0219
#define WM_INPUTLANGCHANGE 0x0051
#define WM_DPICHANGED     0x02E0
#define WM_NCMOUSELEAVE   0x02A2
#define WM_MOUSELEAVE     0x02A3
#define WM_DISPLAYCHANGE  0x007E
#define WM_USER           0x0400
#define WM_APP            0x8000

#define MK_LBUTTON  0x0001
#define MK_RBUTTON  0x0002
#define MK_SHIFT    0x0004
#define MK_CONTROL  0x0008
#define MK_MBUTTON  0x0010
#define MK_XBUTTON1 0x0020
#define MK_XBUTTON2 0x0040
#define XBUTTON1    0x0001
#define XBUTTON2    0x0002
#define WHEEL_DELTA 120
#define GET_WHEEL_DELTA_WPARAM(w) ((short)HIWORD(w))
#define GET_XBUTTON_WPARAM(w)     (HIWORD(w))
#define GET_KEYSTATE_WPARAM(w)    (LOWORD(w))
#define GET_X_LPARAM(lp)          ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp)          ((int)(short)HIWORD(lp))
#define MAKELPARAM(l, h)          ((LPARAM)(DWORD)MAKELONG(l, h))
#define MAKEWPARAM(l, h)          ((WPARAM)(DWORD)MAKELONG(l, h))
#define MAKEINTRESOURCEA(i)       ((LPSTR)((ULONG_PTR)((WORD)(i))))
#define MAKEINTRESOURCEW(i)       ((LPWSTR)((ULONG_PTR)((WORD)(i))))
#define MAKEINTRESOURCE           MAKEINTRESOURCEA
#define TME_HOVER     0x00000001u
#define TME_LEAVE     0x00000002u
#define TME_NONCLIENT 0x00000010u
#define TME_CANCEL    0x80000000u

#define PM_NOREMOVE 0x0000u
#define PM_REMOVE   0x0001u
#define PM_NOYIELD  0x0002u
#define QS_ALLINPUT 0x04FFu
#define MWMO_INPUTAVAILABLE 0x0004u
#define MWMO_ALERTABLE      0x0002u

ATOM    RegisterClassA(const WNDCLASSA *c);
ATOM    RegisterClassW(const WNDCLASSW *c);
ATOM    RegisterClassExA(const WNDCLASSEXA *c);
ATOM    RegisterClassExW(const WNDCLASSEXW *c);
BOOL    UnregisterClassA(LPCSTR name, HINSTANCE inst);
BOOL    UnregisterClassW(LPCWSTR name, HINSTANCE inst);
HWND    CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
                        HMENU menu, HINSTANCE inst, LPVOID param);
HWND    CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
                        HMENU menu, HINSTANCE inst, LPVOID param);
BOOL    DestroyWindow(HWND w);
LRESULT DefWindowProcA(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT DefWindowProcW(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT CallWindowProcA(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT CallWindowProcW(WNDPROC p, HWND w, UINT m, WPARAM wp, LPARAM lp);
BOOL    ShowWindow(HWND w, int cmd);
BOOL    ShowWindowAsync(HWND w, int cmd);
BOOL    UpdateWindow(HWND w);
BOOL    SetWindowPos(HWND w, HWND after, int x, int y, int cx, int cy, UINT flags);
BOOL    MoveWindow(HWND w, int x, int y, int cx, int cy, BOOL repaint);
BOOL    GetClientRect(HWND w, LPRECT r);
BOOL    GetWindowRect(HWND w, LPRECT r);
BOOL    AdjustWindowRect(LPRECT r, DWORD style, BOOL menu);
BOOL    AdjustWindowRectEx(LPRECT r, DWORD style, BOOL menu, DWORD ex);
BOOL    AdjustWindowRectExForDpi(LPRECT r, DWORD style, BOOL menu, DWORD ex, UINT dpi);
LONG_PTR SetWindowLongPtrA(HWND w, int index, LONG_PTR value);
LONG_PTR SetWindowLongPtrW(HWND w, int index, LONG_PTR value);
LONG_PTR GetWindowLongPtrA(HWND w, int index);
LONG_PTR GetWindowLongPtrW(HWND w, int index);
#define SetWindowLongA(w, i, v) ((LONG)SetWindowLongPtrA((w), (i), (v)))
#define SetWindowLongW(w, i, v) ((LONG)SetWindowLongPtrW((w), (i), (v)))
#define GetWindowLongA(w, i)    ((LONG)GetWindowLongPtrA((w), (i)))
#define GetWindowLongW(w, i)    ((LONG)GetWindowLongPtrW((w), (i)))
BOOL    SetWindowTextA(HWND w, LPCSTR text);
BOOL    SetWindowTextW(HWND w, LPCWSTR text);
int     GetWindowTextA(HWND w, LPSTR text, int count);
int     GetWindowTextW(HWND w, LPWSTR text, int count);
int     GetClassNameA(HWND w, LPSTR name, int count);
BOOL    IsWindow(HWND w);
BOOL    IsWindowVisible(HWND w);
BOOL    IsWindowUnicode(HWND w);
BOOL    IsIconic(HWND w);
BOOL    IsZoomed(HWND w);
BOOL    IsChild(HWND parent, HWND w);
BOOL    EnableWindow(HWND w, BOOL enable);
BOOL    GetWindowPlacement(HWND w, WINDOWPLACEMENT *p);
BOOL    SetWindowPlacement(HWND w, const WINDOWPLACEMENT *p);
DWORD   GetWindowThreadProcessId(HWND w, LPDWORD pid);
HWND    GetForegroundWindow(void);
BOOL    SetForegroundWindow(HWND w);
BOOL    AllowSetForegroundWindow(DWORD pid);
BOOL    BringWindowToTop(HWND w);
HWND    GetActiveWindow(void);
HWND    SetActiveWindow(HWND w);
HWND    GetFocus(void);
HWND    SetFocus(HWND w);
HWND    FindWindowA(LPCSTR cls, LPCSTR title);
HWND    FindWindowW(LPCWSTR cls, LPCWSTR title);
HWND    GetDesktopWindow(void);
typedef BOOL (CALLBACK *WNDENUMPROC)(HWND, LPARAM);
BOOL    EnumWindows(WNDENUMPROC proc, LPARAM lp);
BOOL    InvalidateRect(HWND w, const RECT *r, BOOL erase);
BOOL    ValidateRect(HWND w, const RECT *r);
BOOL    TrackMouseEvent(LPTRACKMOUSEEVENT t);
BOOL    FlashWindow(HWND w, BOOL invert);

/* ---- Messages ------------------------------------------------------------------------------------------------ */
BOOL    PeekMessageA(LPMSG m, HWND w, UINT min, UINT max, UINT flags);
BOOL    PeekMessageW(LPMSG m, HWND w, UINT min, UINT max, UINT flags);
BOOL    GetMessageA(LPMSG m, HWND w, UINT min, UINT max);
BOOL    GetMessageW(LPMSG m, HWND w, UINT min, UINT max);
BOOL    TranslateMessage(const MSG *m);
LRESULT DispatchMessageA(const MSG *m);
LRESULT DispatchMessageW(const MSG *m);
BOOL    WaitMessage(void);
BOOL    PostMessageA(HWND w, UINT m, WPARAM wp, LPARAM lp);
BOOL    PostMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT SendMessageA(HWND w, UINT m, WPARAM wp, LPARAM lp);
LRESULT SendMessageW(HWND w, UINT m, WPARAM wp, LPARAM lp);
BOOL    PostThreadMessageA(DWORD tid, UINT m, WPARAM wp, LPARAM lp);
BOOL    PostThreadMessageW(DWORD tid, UINT m, WPARAM wp, LPARAM lp);
VOID    PostQuitMessage(int code);
DWORD   MsgWaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD wake);
DWORD   MsgWaitForMultipleObjectsEx(DWORD n, const HANDLE *h, DWORD ms, DWORD wake, DWORD flags);
LONG    GetMessageTime(void);
LPARAM  GetMessageExtraInfo(void);
#define SendMessage SendMessageA
#define PostMessage PostMessageA
#define DispatchMessage DispatchMessageA
#define PeekMessage PeekMessageA

/* ---- Raw input ----------------------------------------------------------------------------------------------- */
typedef struct tagRAWINPUTDEVICE { USHORT usUsagePage, usUsage; DWORD dwFlags; HWND hwndTarget; } RAWINPUTDEVICE, *PRAWINPUTDEVICE;
typedef const RAWINPUTDEVICE *PCRAWINPUTDEVICE;
typedef struct tagRAWINPUTHEADER { DWORD dwType, dwSize; HANDLE hDevice; WPARAM wParam; } RAWINPUTHEADER, *PRAWINPUTHEADER;
typedef struct tagRAWMOUSE {
    USHORT usFlags;
    union { ULONG ulButtons; struct { USHORT usButtonFlags, usButtonData; }; };
    ULONG ulRawButtons; LONG lLastX, lLastY; ULONG ulExtraInformation;
} RAWMOUSE, *PRAWMOUSE;
typedef struct tagRAWKEYBOARD { USHORT MakeCode, Flags, Reserved, VKey; UINT Message; ULONG ExtraInformation; } RAWKEYBOARD;
typedef struct tagRAWINPUT {
    RAWINPUTHEADER header;
    union { RAWMOUSE mouse; RAWKEYBOARD keyboard; struct { DWORD dwSizeHid, dwCount; BYTE bRawData[1]; } hid; } data;
} RAWINPUT, *PRAWINPUT, *LPRAWINPUT;
#define RIM_TYPEMOUSE    0
#define RIM_TYPEKEYBOARD 1
#define RIM_TYPEHID      2
#define RID_INPUT        0x10000003u
#define RID_HEADER       0x10000005u
#define RIDEV_REMOVE     0x00000001u
#define RIDEV_NOLEGACY   0x00000030u
#define RIDEV_INPUTSINK  0x00000100u
#define RIDEV_DEVNOTIFY  0x00002000u
#define MOUSE_MOVE_RELATIVE      0x00
#define MOUSE_MOVE_ABSOLUTE      0x01
#define MOUSE_VIRTUAL_DESKTOP    0x02
#define RI_MOUSE_LEFT_BUTTON_DOWN   0x0001
#define RI_MOUSE_LEFT_BUTTON_UP     0x0002
#define RI_MOUSE_RIGHT_BUTTON_DOWN  0x0004
#define RI_MOUSE_RIGHT_BUTTON_UP    0x0008
#define RI_MOUSE_MIDDLE_BUTTON_DOWN 0x0010
#define RI_MOUSE_MIDDLE_BUTTON_UP   0x0020
#define RI_MOUSE_BUTTON_4_DOWN      0x0040
#define RI_MOUSE_BUTTON_4_UP        0x0080
#define RI_MOUSE_BUTTON_5_DOWN      0x0100
#define RI_MOUSE_BUTTON_5_UP        0x0200
#define RI_MOUSE_WHEEL              0x0400
#define RI_MOUSE_HWHEEL             0x0800
#define GET_RAWINPUT_CODE_WPARAM(w) ((w) & 0xff)
BOOL    RegisterRawInputDevices(PCRAWINPUTDEVICE d, UINT n, UINT size);
UINT    GetRawInputData(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT header_size);

/* ---- Monitors and display modes ------------------------------------------------------------------------------ */
typedef struct tagMONITORINFO { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; } MONITORINFO, *LPMONITORINFO;
typedef struct tagMONITORINFOEXA { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; CHAR szDevice[32]; } MONITORINFOEXA;
typedef struct tagMONITORINFOEXW { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; WCHAR szDevice[32]; } MONITORINFOEXW;
#define MONITOR_DEFAULTTONULL    0u
#define MONITOR_DEFAULTTOPRIMARY 1u
#define MONITOR_DEFAULTTONEAREST 2u
#define MONITORINFOF_PRIMARY     1u
#define CCHDEVICENAME 32
typedef struct _devicemodeA {
    BYTE dmDeviceName[32]; WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra; DWORD dmFields;
    union { struct { short dmOrientation, dmPaperSize, dmPaperLength, dmPaperWidth, dmScale, dmCopies, dmDefaultSource,
                     dmPrintQuality; }; struct { POINT dmPosition; DWORD dmDisplayOrientation, dmDisplayFixedOutput; }; };
    short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate; BYTE dmFormName[32]; WORD dmLogPixels;
    DWORD dmBitsPerPel, dmPelsWidth, dmPelsHeight; union { DWORD dmDisplayFlags, dmNup; }; DWORD dmDisplayFrequency;
    DWORD dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
} DEVMODEA, *PDEVMODEA, *LPDEVMODEA;
typedef struct _devicemodeW {
    WCHAR dmDeviceName[32]; WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra; DWORD dmFields;
    union { struct { short dmOrientation, dmPaperSize, dmPaperLength, dmPaperWidth, dmScale, dmCopies, dmDefaultSource,
                     dmPrintQuality; }; struct { POINT dmPosition; DWORD dmDisplayOrientation, dmDisplayFixedOutput; }; };
    short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate; WCHAR dmFormName[32]; WORD dmLogPixels;
    DWORD dmBitsPerPel, dmPelsWidth, dmPelsHeight; union { DWORD dmDisplayFlags, dmNup; }; DWORD dmDisplayFrequency;
    DWORD dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
} DEVMODEW, *PDEVMODEW, *LPDEVMODEW;
#define ENUM_CURRENT_SETTINGS  ((DWORD)-1)
#define ENUM_REGISTRY_SETTINGS ((DWORD)-2)
#define DM_BITSPERPEL       0x00040000u
#define DM_PELSWIDTH        0x00080000u
#define DM_PELSHEIGHT       0x00100000u
#define DM_DISPLAYFREQUENCY 0x00400000u
#define DM_POSITION         0x00000020u
HMONITOR MonitorFromWindow(HWND w, DWORD flags);
HMONITOR MonitorFromPoint(POINT p, DWORD flags);
HMONITOR MonitorFromRect(const RECT *r, DWORD flags);
BOOL    GetMonitorInfoA(HMONITOR m, LPMONITORINFO info);
BOOL    GetMonitorInfoW(HMONITOR m, LPMONITORINFO info);
#define GetMonitorInfo GetMonitorInfoA
BOOL    EnumDisplaySettingsA(LPCSTR device, DWORD mode, DEVMODEA *dm);
BOOL    EnumDisplaySettingsW(LPCWSTR device, DWORD mode, DEVMODEW *dm);
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXVSCROLL 2
#define SM_CYCAPTION 4
#define SM_CXBORDER 5
#define SM_CYBORDER 6
#define SM_CXDOUBLECLK 36
#define SM_CYDOUBLECLK 37
#define SM_CXFRAME 32
#define SM_CYFRAME 33
#define SM_CMONITORS 80
#define SM_XVIRTUALSCREEN 76
#define SM_YVIRTUALSCREEN 77
#define SM_CXVIRTUALSCREEN 78
#define SM_CYVIRTUALSCREEN 79
#define SM_SWAPBUTTON 23
#define SM_REMOTESESSION 0x1000
#define SM_CXICON 11
#define SM_CYICON 12
#define SM_CXSMICON 49
#define SM_CYSMICON 50
int     GetSystemMetrics(int index);
int     GetSystemMetricsForDpi(int index, UINT dpi);
typedef void *DPI_AWARENESS_CONTEXT;
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE    ((DPI_AWARENESS_CONTEXT)-3)
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#define _DPI_AWARENESS_CONTEXTS_
#define USER_DEFAULT_SCREEN_DPI 96
UINT    GetDpiForWindow(HWND w);
UINT    GetDpiForSystem(void);
BOOL    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT c);
DPI_AWARENESS_CONTEXT SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT c);
BOOL    SetProcessDPIAware(void);
#define SPI_GETSTICKYKEYS      0x003A
#define SPI_SETSTICKYKEYS      0x003B
#define SPI_GETWORKAREA        0x0030
#define SPI_GETMOUSESPEED      0x0070
#define SPI_GETSCREENSAVEACTIVE 0x0010
#define SPI_SETSCREENSAVEACTIVE 0x0011
#define SPIF_UPDATEINIFILE     0x0001u
#define SPIF_SENDCHANGE        0x0002u
typedef struct tagSTICKYKEYS { UINT cbSize; DWORD dwFlags; } STICKYKEYS, *LPSTICKYKEYS;
#define SKF_STICKYKEYSON  0x00000001u
#define SKF_HOTKEYACTIVE  0x00000004u
#define SKF_CONFIRMHOTKEY 0x00000008u
BOOL    SystemParametersInfoA(UINT action, UINT param, PVOID data, UINT winini);
BOOL    SystemParametersInfoW(UINT action, UINT param, PVOID data, UINT winini);
#define EXECUTION_STATE DWORD
#define ES_CONTINUOUS       0x80000000u
#define ES_DISPLAY_REQUIRED 0x00000002u
#define ES_SYSTEM_REQUIRED  0x00000001u
DWORD   SetThreadExecutionState(DWORD flags);

/* ---- Cursor and capture -------------------------------------------------------------------------------------- */
#define IDC_ARROW       MAKEINTRESOURCEA(32512)
#define IDC_IBEAM       MAKEINTRESOURCEA(32513)
#define IDC_WAIT        MAKEINTRESOURCEA(32514)
#define IDC_CROSS       MAKEINTRESOURCEA(32515)
#define IDC_SIZENWSE    MAKEINTRESOURCEA(32642)
#define IDC_SIZENESW    MAKEINTRESOURCEA(32643)
#define IDC_SIZEWE      MAKEINTRESOURCEA(32644)
#define IDC_SIZENS      MAKEINTRESOURCEA(32645)
#define IDC_SIZEALL     MAKEINTRESOURCEA(32646)
#define IDC_NO          MAKEINTRESOURCEA(32648)
#define IDC_HAND        MAKEINTRESOURCEA(32649)
#define IDC_APPSTARTING MAKEINTRESOURCEA(32650)
#define IDI_APPLICATION MAKEINTRESOURCEA(32512)
HCURSOR LoadCursorA(HINSTANCE inst, LPCSTR name);
#define LoadCursor LoadCursorA
HCURSOR LoadCursorW(HINSTANCE inst, LPCWSTR name);
HICON   LoadIconA(HINSTANCE inst, LPCSTR name);
HICON   LoadIconW(HINSTANCE inst, LPCWSTR name);
HCURSOR SetCursor(HCURSOR c);
HCURSOR GetCursor(void);
int     ShowCursor(BOOL show);
BOOL    GetCursorPos(LPPOINT p);
BOOL    SetCursorPos(int x, int y);
BOOL    ClipCursor(const RECT *r);
BOOL    GetClipCursor(LPRECT r);
HWND    SetCapture(HWND w);
BOOL    ReleaseCapture(void);
HWND    GetCapture(void);
BOOL    ScreenToClient(HWND w, LPPOINT p);
BOOL    ClientToScreen(HWND w, LPPOINT p);
int     MapWindowPoints(HWND from, HWND to, LPPOINT pts, UINT n);
HWND    WindowFromPoint(POINT p);
BOOL    EqualRect(const RECT *a, const RECT *b);
BOOL    SetRect(LPRECT r, int l, int t, int rt, int b);
BOOL    PtInRect(const RECT *r, POINT p);
BOOL    IntersectRect(LPRECT out, const RECT *a, const RECT *b);
BOOL    OffsetRect(LPRECT r, int dx, int dy);
BOOL    SetRectEmpty(LPRECT r);
BOOL    IsRectEmpty(const RECT *r);

/* ---- Keyboard ------------------------------------------------------------------------------------------------ */
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_CANCEL 0x03
#define VK_MBUTTON 0x04
#define VK_XBUTTON1 0x05
#define VK_XBUTTON2 0x06
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_CLEAR 0x0C
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SELECT 0x29
#define VK_PRINT 0x2A
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_HELP 0x2F
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_SLEEP 0x5F
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_F13 0x7C
#define VK_F14 0x7D
#define VK_F15 0x7E
#define VK_F16 0x7F
#define VK_F17 0x80
#define VK_F18 0x81
#define VK_F19 0x82
#define VK_F20 0x83
#define VK_F21 0x84
#define VK_F22 0x85
#define VK_F23 0x86
#define VK_F24 0x87
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_BROWSER_BACK 0xA6
#define VK_BROWSER_FORWARD 0xA7
#define VK_VOLUME_MUTE 0xAD
#define VK_VOLUME_DOWN 0xAE
#define VK_VOLUME_UP 0xAF
#define VK_MEDIA_NEXT_TRACK 0xB0
#define VK_MEDIA_PREV_TRACK 0xB1
#define VK_MEDIA_STOP 0xB2
#define VK_MEDIA_PLAY_PAUSE 0xB3
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_8 0xDF
#define VK_OEM_102 0xE2
#define VK_PROCESSKEY 0xE5
#define VK_PACKET 0xE7
#define VK_GAMEPAD_A 0xC3
#define VK_GAMEPAD_VIEW 0xD0
#define KF_EXTENDED 0x0100
#define KF_REPEAT   0x4000
#define KF_UP       0x8000
#define KF_ALTDOWN  0x2000
#define MAPVK_VK_TO_VSC    0u
#define MAPVK_VSC_TO_VK    1u
#define MAPVK_VK_TO_CHAR   2u
#define MAPVK_VSC_TO_VK_EX 3u
#define MAPVK_VK_TO_VSC_EX 4u
SHORT   GetKeyState(int vk);
SHORT   GetAsyncKeyState(int vk);
BOOL    GetKeyboardState(PBYTE keys);
UINT    MapVirtualKeyA(UINT code, UINT type);
UINT    MapVirtualKeyW(UINT code, UINT type);
UINT    MapVirtualKeyExW(UINT code, UINT type, HKL layout);
UINT    MapVirtualKeyExA(UINT code, UINT type, HKL layout);
int     GetKeyNameTextA(LONG lparam, LPSTR out, int size);
int     GetKeyNameTextW(LONG lparam, LPWSTR out, int size);
HKL     GetKeyboardLayout(DWORD tid);
int     ToUnicode(UINT vk, UINT scan, const BYTE *state, LPWSTR out, int size, UINT flags);
SHORT   VkKeyScanW(WCHAR c);
typedef struct tagKEYBDINPUT { WORD wVk, wScan; DWORD dwFlags, time; ULONG_PTR dwExtraInfo; } KEYBDINPUT;
typedef struct tagMOUSEINPUT { LONG dx, dy; DWORD mouseData, dwFlags, time; ULONG_PTR dwExtraInfo; } MOUSEINPUT;
typedef struct tagINPUT { DWORD type; union { MOUSEINPUT mi; KEYBDINPUT ki; }; } INPUT, *LPINPUT;
#define INPUT_MOUSE    0u
#define INPUT_KEYBOARD 1u
#define KEYEVENTF_KEYUP 0x0002u
UINT    SendInput(UINT n, LPINPUT in, int size);

/* ---- Message boxes, the clipboard, event hooks --------------------------------------------------------------- */
#ifndef MB_OK
#define MB_OK              0x00000000u
#define MB_OKCANCEL        0x00000001u
#define MB_YESNOCANCEL     0x00000003u
#define MB_YESNO           0x00000004u
#define MB_ICONERROR       0x00000010u
#define MB_ICONQUESTION    0x00000020u
#define MB_ICONWARNING     0x00000030u
#define MB_ICONINFORMATION 0x00000040u
#endif
#define MB_ICONEXCLAMATION MB_ICONWARNING
#define MB_ICONHAND        MB_ICONERROR
#define MB_ICONSTOP        MB_ICONERROR
#define MB_ICONASTERISK    MB_ICONINFORMATION
#define MB_DEFBUTTON2      0x00000100u
#define MB_APPLMODAL       0x00000000u
#define MB_SYSTEMMODAL     0x00001000u
#define MB_TASKMODAL       0x00002000u
#define MB_SETFOREGROUND   0x00010000u
#define MB_TOPMOST         0x00040000u
#define IDOK     1
#define IDCANCEL 2
#define IDABORT  3
#define IDRETRY  4
#define IDIGNORE 5
#define IDYES    6
#define IDNO     7
int     MessageBoxA(HWND w, LPCSTR text, LPCSTR caption, UINT type);
int     MessageBoxW(HWND w, LPCWSTR text, LPCWSTR caption, UINT type);
BOOL    MessageBeep(UINT type);
#define CF_TEXT        1u
#define CF_UNICODETEXT 13u
BOOL    OpenClipboard(HWND w);
BOOL    CloseClipboard(void);
BOOL    EmptyClipboard(void);
HANDLE  SetClipboardData(UINT fmt, HANDLE data);
HANDLE  GetClipboardData(UINT fmt);
BOOL    IsClipboardFormatAvailable(UINT fmt);
typedef VOID (CALLBACK *WINEVENTPROC)(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
#define EVENT_SYSTEM_FOREGROUND 0x0003u
#define EVENT_OBJECT_SHOW       0x8002u
#define WINEVENT_OUTOFCONTEXT   0x0000u
#define WINEVENT_SKIPOWNPROCESS 0x0002u
#define OBJID_WINDOW 0L
HWINEVENTHOOK SetWinEventHook(DWORD min, DWORD max, HMODULE m, WINEVENTPROC proc, DWORD pid, DWORD tid, DWORD flags);
BOOL    UnhookWinEvent(HWINEVENTHOOK h);

/* ---- GDI: the window's device context, for the framebuffer's fallback presenter ------------------------------ */
typedef struct tagBITMAPINFOHEADER {
    DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage;
    LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant;
} BITMAPINFOHEADER, *PBITMAPINFOHEADER;
typedef struct tagRGBQUAD { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct tagBITMAPINFO { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *PBITMAPINFO, *LPBITMAPINFO;
#define BI_RGB         0u
#define DIB_RGB_COLORS 0u
#define SRCCOPY        0x00CC0020u
#define BLACKONWHITE   1
#define COLORONCOLOR   3
#define HALFTONE       4
#define BLACK_BRUSH    4
#define WHITE_BRUSH    0
#define DKGRAY_BRUSH   3
#define NULL_BRUSH     5
HDC     GetDC(HWND w);
int     ReleaseDC(HWND w, HDC dc);
int     StretchDIBits(HDC dc, int xd, int yd, int wd, int hd, int xs, int ys, int ws, int hs, const VOID *bits,
                      const BITMAPINFO *bi, UINT usage, DWORD rop);
int     SetDIBitsToDevice(HDC dc, int xd, int yd, DWORD w, DWORD h, int xs, int ys, UINT start, UINT lines,
                          const VOID *bits, const BITMAPINFO *bi, UINT usage);
int     SetStretchBltMode(HDC dc, int mode);
BOOL    SetBrushOrgEx(HDC dc, int x, int y, LPPOINT old);
HGDIOBJ GetStockObject(int i);
int     FillRect(HDC dc, const RECT *r, HBRUSH b);
HBRUSH  CreateSolidBrush(COLORREF c);
BOOL    DeleteObject(HGDIOBJ o);
int     GetDeviceCaps(HDC dc, int index);
HRGN    CreateRectRgn(int l, int t, int r, int b);
typedef struct __attribute__((packed)) tagBITMAPFILEHEADER {
    WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits;
} BITMAPFILEHEADER, *PBITMAPFILEHEADER;
#define LOGPIXELSX 88
#define LOGPIXELSY 90

/* ---- XInput: gamepads through SDL3 --------------------------------------------------------------------------- */
typedef struct _XINPUT_GAMEPAD {
    WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
} XINPUT_GAMEPAD, *PXINPUT_GAMEPAD;
typedef struct _XINPUT_STATE { DWORD dwPacketNumber; XINPUT_GAMEPAD Gamepad; } XINPUT_STATE, *PXINPUT_STATE;
typedef struct _XINPUT_VIBRATION { WORD wLeftMotorSpeed, wRightMotorSpeed; } XINPUT_VIBRATION, *PXINPUT_VIBRATION;
typedef struct _XINPUT_CAPABILITIES {
    BYTE Type, SubType; WORD Flags; XINPUT_GAMEPAD Gamepad; XINPUT_VIBRATION Vibration;
} XINPUT_CAPABILITIES, *PXINPUT_CAPABILITIES;
typedef struct _XINPUT_BATTERY_INFORMATION { BYTE BatteryType, BatteryLevel; } XINPUT_BATTERY_INFORMATION;
#define XUSER_MAX_COUNT 4
#ifndef ERROR_BAD_ARGUMENTS
#define ERROR_BAD_ARGUMENTS 160u
#endif
#define XUSER_INDEX_ANY 0x000000FFu
#define XINPUT_FLAG_GAMEPAD        0x00000001u
#define XINPUT_DEVTYPE_GAMEPAD     0x01
#define XINPUT_DEVSUBTYPE_GAMEPAD  0x01
#define XINPUT_CAPS_FFB_SUPPORTED  0x0001
#define XINPUT_GAMEPAD_DPAD_UP        0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN      0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT      0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT     0x0008
#define XINPUT_GAMEPAD_START          0x0010
#define XINPUT_GAMEPAD_BACK           0x0020
#define XINPUT_GAMEPAD_LEFT_THUMB     0x0040
#define XINPUT_GAMEPAD_RIGHT_THUMB    0x0080
#define XINPUT_GAMEPAD_LEFT_SHOULDER  0x0100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x0200
#define XINPUT_GAMEPAD_A              0x1000
#define XINPUT_GAMEPAD_B              0x2000
#define XINPUT_GAMEPAD_X              0x4000
#define XINPUT_GAMEPAD_Y              0x8000
#define XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE  7849
#define XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE 8689
#define XINPUT_GAMEPAD_TRIGGER_THRESHOLD    30
#define BATTERY_DEVTYPE_GAMEPAD 0x00
#define BATTERY_TYPE_WIRED      0x01
#define BATTERY_LEVEL_FULL      0x03
DWORD   XInputGetState(DWORD user, XINPUT_STATE *state);
DWORD   XInputSetState(DWORD user, XINPUT_VIBRATION *vib);
DWORD   XInputGetCapabilities(DWORD user, DWORD flags, XINPUT_CAPABILITIES *caps);
DWORD   XInputGetBatteryInformation(DWORD user, BYTE type, XINPUT_BATTERY_INFORMATION *info);
void    XInputEnable(BOOL enable);

/* ---- Locale ------------------------------------------------------------------------------------------------- */
typedef DWORD LCID;
typedef DWORD LCTYPE;
#define MAKELCID(lang, sort)        ((DWORD)((((DWORD)((WORD)(sort))) << 16) | ((DWORD)((WORD)(lang)))))
#define MAKELANGID(p, s)            ((((WORD)(s)) << 10) | (WORD)(p))
#define SORT_DEFAULT                0x0
#define LANG_NEUTRAL                0x00
#define SUBLANG_DEFAULT             0x01
#define LOCALE_RETURN_NUMBER        0x20000000u
#define LOCALE_IDEFAULTANSICODEPAGE 0x00001004u
#define LOCALE_USER_DEFAULT         0x0400u
#define LOCALE_SYSTEM_DEFAULT       0x0800u
#define LOCALE_SISO639LANGNAME      0x00000059u
#define LOCALE_SISO3166CTRYNAME     0x0000005Au
#define LOCALE_NAME_MAX_LENGTH      85
int     GetLocaleInfoA(LCID lcid, LCTYPE type, LPSTR out, int size);
int     GetLocaleInfoW(LCID lcid, LCTYPE type, LPWSTR out, int size);
int     GetUserDefaultLocaleName(LPWSTR out, int size);
LCID    GetUserDefaultLCID(void);
WORD    GetUserDefaultUILanguage(void);
#ifndef LPTSTR
typedef LPSTR LPTSTR;
typedef LPCSTR LPCTSTR;
#endif

/* ---- The rest of what the Scenario Editor uses (editor/CMakeLists.txt) ---------------------------------------- */
#define CS_CLASSDC 0x0040
#define CreateWindowW(cls, title, style, x, y, w, h, parent, menu, inst, param) \
    CreateWindowExW(0, cls, title, style, x, y, w, h, parent, menu, inst, param)
#define WM_QUERYENDSESSION 0x0011
#define WM_ENDSESSION 0x0016
#define WM_SETICON 0x0080
#define WM_DROPFILES 0x0233
#define ICON_SMALL 0
#define ICON_BIG 1
#define GCLP_HCURSOR (-12)
#define GCLP_HICON (-14)
#define GCLP_HICONSM (-34)
#define GCL_STYLE (-26)
ULONG_PTR GetClassLongPtrW(HWND w, int index);
#define GetClassLongPtr GetClassLongPtrW
#define IMAGE_BITMAP 0
#define IMAGE_ICON 1
#define IMAGE_CURSOR 2
#define LR_DEFAULTCOLOR 0x0000
#define LR_LOADFROMFILE 0x0010
#define LR_DEFAULTSIZE 0x0040
#define LR_SHARED 0x8000
HANDLE  LoadImageW(HINSTANCE inst, LPCWSTR name, UINT type, int cx, int cy, UINT flags);
#define GW_HWNDNEXT 2
#define GW_HWNDPREV 3
#define GW_OWNER 4
#define GW_CHILD 5
HWND    GetWindow(HWND w, UINT cmd);
typedef struct { UINT cbSize; HWND hwnd; DWORD dwFlags; UINT uCount; DWORD dwTimeout; } FLASHWINFO, *PFLASHWINFO;
#define FLASHW_STOP 0
#define FLASHW_CAPTION 1
#define FLASHW_TRAY 2
#define FLASHW_ALL 3
#define FLASHW_TIMER 4
#define FLASHW_TIMERNOFG 12
BOOL    FlashWindowEx(PFLASHWINFO info);
BOOL    ShutdownBlockReasonCreate(HWND w, LPCWSTR reason);
BOOL    ShutdownBlockReasonDestroy(HWND w);
/* Files dropped on a window (SDL's drop events): WM_DROPFILES with an HDROP for windows that accept them. */
typedef struct HDROP__ *HDROP;
VOID    DragAcceptFiles(HWND w, BOOL accept);
UINT    DragQueryFileW(HDROP drop, UINT index, LPWSTR out, UINT count);
VOID    DragFinish(HDROP drop);
BOOL    DragQueryPoint(HDROP drop, LPPOINT pt);
/* commdlg */
typedef UINT_PTR (CALLBACK *LPOFNHOOKPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct {
    DWORD lStructSize; HWND hwndOwner; HINSTANCE hInstance; LPCWSTR lpstrFilter; LPWSTR lpstrCustomFilter; DWORD nMaxCustFilter;
    DWORD nFilterIndex; LPWSTR lpstrFile; DWORD nMaxFile; LPWSTR lpstrFileTitle; DWORD nMaxFileTitle; LPCWSTR lpstrInitialDir;
    LPCWSTR lpstrTitle; DWORD Flags; WORD nFileOffset; WORD nFileExtension; LPCWSTR lpstrDefExt; LPARAM lCustData;
    LPOFNHOOKPROC lpfnHook; LPCWSTR lpTemplateName; void *pvReserved; DWORD dwReserved; DWORD FlagsEx;
} OPENFILENAMEW, *LPOPENFILENAMEW;
#define OFN_OVERWRITEPROMPT 0x00000002
#define OFN_HIDEREADONLY 0x00000004
#define OFN_NOCHANGEDIR 0x00000008
#define OFN_PATHMUSTEXIST 0x00000800
#define OFN_FILEMUSTEXIST 0x00001000
#define OFN_EXPLORER 0x00080000
BOOL    GetOpenFileNameW(LPOPENFILENAMEW o);
BOOL    GetSaveFileNameW(LPOPENFILENAMEW o);
/* The desktop's file picker (SDL3), modal for the calling thread: kind 0 open, 1 save, 2 folder. 1 and a Windows-form path
 * in out when one was chosen. */
int     w32_file_dialog(int kind, HWND owner, LPCWSTR folder, LPCWSTR name, LPCWSTR filter_name, LPCWSTR patterns,
                        LPWSTR out, DWORD out_count);
/* winmm's PlaySound: a WAV file or one in memory (SND_MEMORY), through SDL3's audio. */
#define SND_SYNC 0x0000
#define SND_ASYNC 0x0001
#define SND_NODEFAULT 0x0002
#define SND_MEMORY 0x0004
#define SND_LOOP 0x0008
#define SND_NOSTOP 0x0010
#define SND_PURGE 0x0040
#define SND_FILENAME 0x00020000
BOOL    PlaySoundW(LPCWSTR sound, HMODULE mod, DWORD flags);
BOOL    PlaySoundA(LPCSTR sound, HMODULE mod, DWORD flags);
/* A program's entry point when it is a Windows program (ma2_wwinmain: main() calls it). */
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show);
int     wmain(int argc, wchar_t **argv);            /* (ma2_wmain) */

/* ---- This port --------------------------------------------------------------------------------------------- */
/* The SDL_Window behind an HWND (it is the HWND), or NULL for one that is not a window. */
void   *w32_sdl_window(HWND w);
/* Starts this layer's UI thread, which initializes SDL3 (video and gamepads) and owns its windows; 1 when SDL's
 * video is up. Loading SDL3 (LoadLibrary) calls it first, so SDL is always started on that thread. */
int     w32_ui_ensure(void);
/* Runs fn(arg) on the UI thread and waits for it (SDL calls that belong on SDL's main thread). */
void    w32_ui_call(void (*fn)(void *), void *arg);

#ifdef __cplusplus
}
#endif
#endif /* !_WIN32 */
#endif
