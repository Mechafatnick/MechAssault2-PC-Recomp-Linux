/* main() for a Windows console program written with wmain (the editor's fmt_test): its arguments as wide text. */
#include <windows.h>
#include <stdlib.h>

int wmain(int argc, wchar_t **argv);

int main(int argc, char **argv)
{
    wchar_t **w = (wchar_t **)calloc((size_t)argc + 1, sizeof *w);
    int i;
    if (!w) return 1;
    for (i = 0; i < argc; i++) {
        int n = MultiByteToWideChar(CP_UTF8, 0, argv[i], -1, NULL, 0);
        w[i] = (wchar_t *)calloc((size_t)(n > 0 ? n : 1), sizeof(wchar_t));
        if (w[i] && n > 0) MultiByteToWideChar(CP_UTF8, 0, argv[i], -1, w[i], n);
    }
    return wmain(argc, w);
}
