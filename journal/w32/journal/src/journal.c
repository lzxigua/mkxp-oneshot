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

#define WINDOW_STYLE (WS_OVERLAPPEDWINDOW ^ (WS_THICKFRAME | WS_MAXIMIZEBOX))

static const WCHAR journal_classname[] = L"journal";

static HBITMAP image_handle = NULL;
static HANDLE image_mutex = NULL;

static DWORD err = 0;

static HWND window = NULL;

static char DataPath[512];

// Directory of this executable, with no trailing backslash.
static void resolveDataPath(void)
{
    char exePath[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exePath, MAX_PATH);
    memset(DataPath, 0, sizeof(DataPath));
    if (n == 0 || n >= MAX_PATH)
        return;

    char *slash = strrchr(exePath, '\\');
    if (slash)
        *slash = 0;

    strncpy(DataPath, exePath, sizeof(DataPath) - 1);
}

static void loadImage(const char *name)
{
    char imagePath[IMAGE_PATH_MAX_SIZE];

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

    if (DataPath[0]) {
        // <exe dir>\Graphics\Journal\<lang>\<name>.bmp
        if (langCode[0]) {
            snprintf(imagePath, sizeof(imagePath), "%s\\Graphics\\Journal\\%s\\%s.bmp",
                     DataPath, langCode, imageName);
            image_handle = LoadImageA(NULL, imagePath, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
        }

        // fall back to the untranslated file in the journal root
        if (!image_handle) {
            snprintf(imagePath, sizeof(imagePath), "%s\\Graphics\\Journal\\%s.bmp",
                     DataPath, imageName);
            image_handle = LoadImageA(NULL, imagePath, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
            if (!image_handle)
                err = GetLastError();
        }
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

        WaitForSingleObject(image_mutex, INFINITE);
        hdc = BeginPaint(hwnd, &ps);
        hdcMem = CreateCompatibleDC(hdc);
        HGDIOBJ oldBitmap = SelectObject(hdcMem, image_handle);
        BitBlt(hdc, 0, 0, DEFAULT_WIDTH, DEFAULT_HEIGHT, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, oldBitmap);
        DeleteDC(hdcMem);
        EndPaint(hwnd, &ps);
        ReleaseMutex(image_mutex);
    } break;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int do_journal(const char *page)
{
    HINSTANCE module = GetModuleHandleW(NULL);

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

    // Dispatch messages until the window closes.
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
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
