#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>

extern int do_niko(int x, int y);
extern int do_journal(const char *page);

// Convert a UTF-16 argument to a UTF-8 narrow string. Returns FALSE on failure.
static BOOL arg_to_utf8(LPCWSTR src, char *dst, int dstSize)
{
    if (!src || !dst || dstSize <= 0)
        return FALSE;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, dstSize, NULL, NULL);
    return n > 0;
}

int WINAPI wWinMain(HINSTANCE hInstance,
                    HINSTANCE hPrevInstance,
                    LPWSTR lpCmdLine,
                    int nCmdShow)
{
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int result;

    if (!argv)
        return do_journal(NULL);

    if (argc == 3) {
        // two numeric arguments: walk animation
        int x = _wtoi(argv[1]);
        int y = _wtoi(argv[2]);
        result = do_niko(x, y);
    } else if (argc == 2 && argv[1][0] != L'\0') {
        // one argument: journal showing that page
        char page[256];
        if (arg_to_utf8(argv[1], page, sizeof(page)))
            result = do_journal(page);
        else
            result = do_journal(NULL);
    } else {
        // no arguments: journal on the bundled default page
        result = do_journal(NULL);
    }

    LocalFree(argv);
    return result;
}
