#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

extern int do_niko(int x, int y);
extern int do_journal(const char *page);

#define PIPE_NAME L"\\\\.\\pipe\\oneshot-game-to-journal"
#define IN_BUFFER_SIZE 256

// Convert a UTF-16 argument to a UTF-8 narrow string. Returns FALSE on failure.
static BOOL arg_to_utf8(LPCWSTR src, char *dst, int dstSize)
{
    if (!src || !dst || dstSize <= 0)
        return FALSE;
    return WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, dstSize, NULL, NULL) > 0;
}

// Send one fixed-size message to a running journal instance.
//
// The journal creates this pipe as its server, so this is the client side of
// the same protocol the game used: 256 bytes, a leading NUL meaning "quit".
// Returns TRUE when the message was written.
static BOOL send_page(const char *page)
{
    char message[IN_BUFFER_SIZE];
    DWORD written = 0;

    memset(message, 0, sizeof(message));
    if (page && page[0])
        strncpy(message, page, sizeof(message) - 1);

    HANDLE pipe = CreateFileW(PIPE_NAME, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (pipe == INVALID_HANDLE_VALUE)
        return FALSE;

    BOOL ok = WriteFile(pipe, message, IN_BUFFER_SIZE, &written, NULL)
              && written == IN_BUFFER_SIZE;
    CloseHandle(pipe);
    return ok;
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
    int result = 0;

    if (!argv)
        return do_journal(NULL);

    if (argc >= 2 && wcscmp(argv[1], L"--send") == 0) {
        // --send <page>   drive an already-running journal
        char page[256];
        BOOL ok = FALSE;
        if (argc >= 3 && arg_to_utf8(argv[2], page, sizeof(page)))
            ok = send_page(page);
        else
            ok = send_page(NULL);   // no page: ask the instance to close
        result = ok ? 0 : 2;
    } else if (argc == 3) {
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
