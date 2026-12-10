/* main() for a Windows program (one with wWinMain, such as the Scenario Editor): its command line without the program
 * name, as Windows hands it over. Linked only into programs that ask for it (ma2_wwinmain in platform/CMakeLists.txt). */
#include <windows.h>

int main(void)
{
    LPWSTR cmd = GetCommandLineW();
    if (!cmd) cmd = (LPWSTR)L"";
    if (*cmd == L'"') { cmd++; while (*cmd && *cmd != L'"') cmd++; if (*cmd) cmd++; }
    else while (*cmd && *cmd != L' ' && *cmd != L'\t') cmd++;
    while (*cmd == L' ' || *cmd == L'\t') cmd++;
    return wWinMain(GetModuleHandleW(NULL), NULL, cmd, SW_SHOWDEFAULT);
}
