#define WINVER 0x0600
#define _WIN32_WINNT 0x0600
// needed to suppress warnings about wcscpy and such
#define _CRT_SECURE_NO_WARNINGS 1

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define DEFAULT_WIDTH 800
#define DEFAULT_HEIGHT 600
#define IMAGE_PATH_MAX_SIZE 512
#define IN_BUFFER_SIZE 256

#define WINDOW_STYLE (WS_OVERLAPPEDWINDOW ^ (WS_THICKFRAME | WS_MAXIMIZEBOX))

static const WCHAR journal_classname[] = L"journal";

static HBITMAP image_handle = NULL;
static HANDLE image_mutex = NULL;

static DWORD err = 0;

static HWND window = NULL;

static char DataPath[512];

// Registry key holding the folder the game assets live under.
//
// The original read HKCU\Software\OneShot\GameDirectory, written by the game at
// install time. The mod does the same thing under its own name: OneShot's key
// is left alone, so a real install of the game keeps working next to it.
static const WCHAR REG_SUBKEY[] = L"Software\\Onecraft";
static const WCHAR REG_VALUE[]  = L"GameDirectory";

// Read the asset root from the registry into DataPath as UTF-8.
//
// The value is REG_SZ, which Windows defines as UTF-16, so it is received into
// a wide buffer and converted. Reading it straight into a char buffer is the
// bug the original has: RegQueryValueExW writes UTF-16 and the bytes are then
// used as a narrow string, which turns every path into mojibake.
//
// Returns TRUE when a non-empty value was found. DataPath is cleared either
// way, so a stale path never survives.
static BOOL resolveDataPath(void)
{
    HKEY key;
    WCHAR wide[512];
    DWORD size = (DWORD)sizeof(wide);
    DWORD type = 0;
    LONG rc;
    BOOL ok = FALSE;

    memset(DataPath, 0, sizeof(DataPath));
    memset(wide, 0, sizeof(wide));

    rc = RegOpenKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, KEY_READ, &key);
    if (rc != ERROR_SUCCESS)
        return FALSE;

    rc = RegQueryValueExW(key, REG_VALUE, NULL, &type, (LPBYTE)wide, &size);
    RegCloseKey(key);

    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        // Force a terminator in case the value exactly filled the buffer.
        wide[(sizeof(wide) / sizeof(wide[0])) - 1] = 0;

        if (wide[0] != 0) {
            int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1,
                                        DataPath, (int)sizeof(DataPath), NULL, NULL);
            if (n > 1) {
                ok = TRUE;
            } else {
                // Too long for the buffer, or not convertible: drop it rather
                // than hand a truncated path to LoadImageA.
                memset(DataPath, 0, sizeof(DataPath));
            }
        }
    }

    return ok;
}

// Try to load one page from the current DataPath.
//
// Split out of loadImage so it can be attempted twice: once with the path read
// at startup, and once after re-reading the registry. The player can uninstall
// or move the game while the window is open, which changes where the pages are
// without changing anything this process knows about.
static HBITMAP loadFromDataPath(const char *imageName, const char *langCode)
{
    char imagePath[IMAGE_PATH_MAX_SIZE];
    HBITMAP handle = NULL;

    if (!DataPath[0])
        return NULL;

    // <DataPath>\Graphics\Journal\<lang>\<name>.bmp
    if (langCode[0]) {
        snprintf(imagePath, sizeof(imagePath), "%s\\Graphics\\Journal\\%s\\%s.bmp",
                 DataPath, langCode, imageName);
        handle = LoadImageA(NULL, imagePath, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
    }

    // fall back to the untranslated file in the journal root
    if (!handle) {
        snprintf(imagePath, sizeof(imagePath), "%s\\Graphics\\Journal\\%s.bmp",
                 DataPath, imageName);
        handle = LoadImageA(NULL, imagePath, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
        if (!handle)
            err = GetLastError();
    }

    return handle;
}

static void loadImage(const char *name)
{
    if (image_handle) {
        DeleteObject(image_handle);
        image_handle = NULL;
    }

    // handle default as a special case, since we keep that image inside the exe
    if (!name || strcmp(name, "default") == 0) {
        image_handle = LoadBitmapA(GetModuleHandleW(NULL), "default");
        return;
    }

    // names come in the format XX_YY
    // where XX is the image (ex: c1)
    // and YY is the lang code (ex: ja, or pt_br)
    char imageName[256];
    char *langCode = NULL;
    char *emptyString = "";

    strncpy(imageName, name, sizeof(imageName) - 1);
    imageName[sizeof(imageName) - 1] = 0;

    langCode = strchr(imageName, '_');
    if (langCode) {
        // c1_ja becomes "c1\0ja": imageName is "c1", langCode is "ja"
        (*langCode) = 0;
        langCode++;
    } else {
        langCode = emptyString;
    }

    image_handle = loadFromDataPath(imageName, langCode);

    // A miss may mean the folder moved, not that the page is gone. The mod
    // rewrites the registry when it notices the game moved, so re-reading it
    // once picks the new location up without restarting the viewer.
    if (!image_handle) {
        char previous[sizeof(DataPath)];
        strncpy(previous, DataPath, sizeof(previous) - 1);
        previous[sizeof(previous) - 1] = 0;

        if (resolveDataPath() && strcmp(previous, DataPath) != 0)
            image_handle = loadFromDataPath(imageName, langCode);
    }

    // Nothing loaded: keep a page on screen rather than a blank window.
    if (!image_handle)
        image_handle = LoadBitmapA(GetModuleHandleW(NULL), "default");
}

// Window procedure
LRESULT CALLBACK journal_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc;
        HDC hdcMem;

        hdc = BeginPaint(hwnd, &ps);
        if (image_mutex)
            WaitForSingleObject(image_mutex, INFINITE);
        if (image_handle) {
            hdcMem = CreateCompatibleDC(hdc);
            HGDIOBJ oldBitmap = SelectObject(hdcMem, image_handle);
            BitBlt(hdc, 0, 0, DEFAULT_WIDTH, DEFAULT_HEIGHT, hdcMem, 0, 0, SRCCOPY);
            SelectObject(hdcMem, oldBitmap);
            DeleteDC(hdcMem);
        }
        EndPaint(hwnd, &ps);
        if (image_mutex)
            ReleaseMutex(image_mutex);
    } break;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

// IPC thread: the page-switch channel the game writes to.
//
// Kept byte-compatible with the original: 256-byte fixed messages on
// \\.\pipe\oneshot-game-to-journal, where a leading NUL means "quit". A
// caller that only wants the standalone window can ignore it; a caller that
// drives the journal over the pipe (this mod) uses it to change pages while
// the window is already open.
static DWORD WINAPI ipc_thread(LPVOID lpParam)
{
    (void)lpParam;

    char message[IN_BUFFER_SIZE];
    DWORD len;

    HANDLE pipe = CreateNamedPipeW(L"\\\\.\\pipe\\oneshot-game-to-journal",
                                   PIPE_ACCESS_INBOUND,
                                   PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                   PIPE_UNLIMITED_INSTANCES,
                                   IN_BUFFER_SIZE,
                                   IN_BUFFER_SIZE,
                                   0,
                                   NULL);
    if (pipe == INVALID_HANDLE_VALUE)
        return 1;

    for (;;) {
        // A NULL return here is the normal "client went away" case; retrying
        // keeps the server alive across reconnects, as the original did.
        if (!ConnectNamedPipe(pipe, NULL)) {
            if (GetLastError() != ERROR_PIPE_CONNECTED)
                continue;
        }
        for (;;) {
            if (ReadFile(pipe, message, IN_BUFFER_SIZE, &len, NULL) && len == IN_BUFFER_SIZE) {
                if (message[0] == 0) {
                    // Ask the UI thread to close rather than killing the process
                    // from here, so the window and the bitmaps are released.
                    if (window)
                        PostMessageW(window, WM_CLOSE, 0, 0);
                    return 0;
                }
                if (image_mutex)
                    WaitForSingleObject(image_mutex, INFINITE);
                loadImage(message);
                if (window)
                    InvalidateRect(window, NULL, FALSE);
                if (image_mutex)
                    ReleaseMutex(image_mutex);
            } else {
                break;
            }
        }
        DisconnectNamedPipe(pipe);
    }

    return 0;
}

int do_journal(const char *page)
{
    HINSTANCE module = GetModuleHandleW(NULL);

    // Assets come from the registry-set game folder. When the key is absent the
    // bundled clover still draws, so the window opens instead of failing.
    resolveDataPath();

    // Load the requested page, or the bundled clover when none was given.
    if (page && page[0])
        loadImage(page);
    else
        loadImage("default");

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize           = sizeof(wc);
    wc.style            = 0;
    wc.lpfnWndProc      = journal_proc;
    wc.cbClsExtra       = 0;
    wc.cbWndExtra       = 0;
    wc.hInstance        = module;
    // The original registers these two icons with a NULL hInstance:
    //   wc.hIcon   = LoadIcon(NULL, L"MAINICON");   -> name not found, NULL
    //   wc.hIconSm = LoadIcon(NULL, IDI_APPLICATION);
    // IDI_APPLICATION is a MAKEINTRESOURCE constant, so it still resolves and
    // the small icon slot ends up holding the stock application icon. That is
    // the icon the taskbar shows, and the big slot stays empty, which is why
    // the title bar has no icon. Reproduced here rather than "cleaned up".
    wc.hIcon            = NULL;
    wc.hCursor          = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground    = NULL;
    wc.lpszMenuName     = NULL;
    wc.lpszClassName    = journal_classname;
    wc.hIconSm          = LoadIconW(NULL, IDI_APPLICATION);

    if (!RegisterClassExW(&wc))
        return 1;

    RECT winrect;
    winrect.left = 0;
    winrect.top = 0;
    winrect.right = DEFAULT_WIDTH;
    winrect.bottom = DEFAULT_HEIGHT;
    AdjustWindowRectEx(&winrect, WINDOW_STYLE, FALSE, 0);

    window = CreateWindowExW(WS_EX_COMPOSITED | WS_EX_LAYERED,
                             journal_classname,
                             L"",
                             WINDOW_STYLE,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             winrect.right - winrect.left,
                             winrect.bottom - winrect.top,
                             NULL, NULL, module, NULL);
    if (!window)
        return 1;

    // The green key stays: source art is drawn on pure green.
    SetLayeredWindowAttributes(window, RGB(0, 255, 0), 0, LWA_COLORKEY);

    image_mutex = CreateMutexW(NULL, FALSE, NULL);

    ShowWindow(window, SW_SHOWNOACTIVATE);
    UpdateWindow(window);

    // Start serving page switches. The handle is kept so it can be stopped
    // cleanly; the thread also exits on its own when it sees the quit message.
    HANDLE thread = CreateThread(NULL, 0, ipc_thread, NULL, 0, NULL);

    // Dispatch messages until the window closes.
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (thread) {
        // The thread may be parked in ConnectNamedPipe waiting for a client.
        // Give it a moment to notice the quit, then let it go: the window is
        // already destroyed, so a late InvalidateRect is harmless.
        WaitForSingleObject(thread, 500);
        CloseHandle(thread);
        thread = NULL;
    }

    if (image_handle) {
        DeleteObject(image_handle);
        image_handle = NULL;
    }
    if (image_mutex) {
        CloseHandle(image_mutex);
        image_mutex = NULL;
    }

    return 0;
}
