/* <winhttp.h> on Linux: the types and constants. The callers load winhttp.dll at run time, which is not found here,
 * so their requests report themselves unavailable (the update check's "no_winhttp"). */
#ifndef MA2_LINUX_WINHTTP_H
#define MA2_LINUX_WINHTTP_H
#include <windows.h>
typedef LPVOID HINTERNET;
typedef WORD INTERNET_PORT;
typedef enum { INTERNET_SCHEME_HTTP = 1, INTERNET_SCHEME_HTTPS = 2 } INTERNET_SCHEME;
typedef struct _URL_COMPONENTS {
    DWORD dwStructSize; LPWSTR lpszScheme; DWORD dwSchemeLength; INTERNET_SCHEME nScheme; LPWSTR lpszHostName;
    DWORD dwHostNameLength; INTERNET_PORT nPort; LPWSTR lpszUserName; DWORD dwUserNameLength; LPWSTR lpszPassword;
    DWORD dwPasswordLength; LPWSTR lpszUrlPath; DWORD dwUrlPathLength; LPWSTR lpszExtraInfo; DWORD dwExtraInfoLength;
} URL_COMPONENTS, *LPURL_COMPONENTS;
#define INTERNET_DEFAULT_HTTP_PORT   80
#define INTERNET_DEFAULT_HTTPS_PORT  443
#define WINHTTP_ACCESS_TYPE_DEFAULT_PROXY   0
#define WINHTTP_ACCESS_TYPE_NO_PROXY        1
#define WINHTTP_ACCESS_TYPE_NAMED_PROXY     3
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#define WINHTTP_NO_PROXY_NAME        NULL
#define WINHTTP_NO_PROXY_BYPASS      NULL
#define WINHTTP_NO_REFERER           NULL
#define WINHTTP_DEFAULT_ACCEPT_TYPES NULL
#define WINHTTP_NO_ADDITIONAL_HEADERS NULL
#define WINHTTP_NO_REQUEST_DATA      NULL
#define WINHTTP_HEADER_NAME_BY_INDEX NULL
#define WINHTTP_NO_HEADER_INDEX      NULL
#define WINHTTP_FLAG_SECURE          0x00800000u
#define WINHTTP_OPTION_REDIRECT_POLICY           88
#define WINHTTP_OPTION_REDIRECT_POLICY_NEVER     0
#define WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT  7
#define WINHTTP_OPTION_DISABLE_FEATURE           63
#define WINHTTP_DISABLE_COOKIES                  0x00000001u
#define WINHTTP_QUERY_STATUS_CODE                19
#define WINHTTP_QUERY_FLAG_NUMBER                0x20000000u
#endif
