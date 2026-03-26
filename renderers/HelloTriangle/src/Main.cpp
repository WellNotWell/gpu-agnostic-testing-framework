#include "stdafx.h"
#include "D3D12HelloTriangle.h"

#include <shellapi.h>  // CommandLineToArgvW

// ---------------------------------------------------------------------------
// AppConfig — parsed from command-line arguments
// ---------------------------------------------------------------------------
struct AppConfig
{
    UINT         width        = 1280;
    UINT         height       = 720;
    int          adapterIndex = 0;          // --adapter N
    std::wstring outputPath;               // --output path.png  (empty = interactive)
    bool         listAdapters = false;     // --list-adapters
    bool         help         = false;
};

// ---------------------------------------------------------------------------
// ParseCommandLine
// ---------------------------------------------------------------------------
static AppConfig ParseCommandLine()
{
    AppConfig cfg;
    { DEVMODEW dm{}; dm.dmSize = sizeof(dm); if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) { cfg.width = dm.dmPelsWidth; cfg.height = dm.dmPelsHeight; } }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return cfg;

    for (int i = 1; i < argc; ++i)
    {
        std::wstring arg = argv[i];

        // Returns the next token (increments i) or empty string if missing.
        auto nextStr = [&]() -> std::wstring {
            if (i + 1 >= argc) return L"";
            return argv[++i];
        };
        auto nextInt = [&]() -> int {
            return _wtoi(nextStr().c_str());
        };

        if      (arg == L"--adapter"  || arg == L"-a")  cfg.adapterIndex = nextInt();
        else if (arg == L"--output"   || arg == L"-o")  cfg.outputPath   = nextStr();
        else if (arg == L"--width")                      cfg.width        = (UINT)nextInt();
        else if (arg == L"--height")                     cfg.height       = (UINT)nextInt();
        else if (arg == L"--list-adapters" || arg == L"-l") cfg.listAdapters = true;
        else if (arg == L"--help"     || arg == L"-h")  cfg.help = true;
    }

    LocalFree(argv);
    return cfg;
}

// ---------------------------------------------------------------------------
// PrintUsage
// ---------------------------------------------------------------------------
static void PrintUsage(const wchar_t* exe)
{
    wprintf(
        L"Usage: %s [options]\n"
        L"\n"
        L"Options:\n"
        L"  --adapter   N          Select GPU by index (default: 0)\n"
        L"  --output    path.png   Render one frame, save as PNG, and exit\n"
        L"  --width     pixels     Render width  (default: screen width)\n"
        L"  --height    pixels     Render height (default: screen height)\n"
        L"  --list-adapters        Print available GPUs and exit\n"
        L"  --help                 Show this help\n"
        L"\n"
        L"Examples:\n"
        L"  HelloTriangle.exe --list-adapters\n"
        L"  HelloTriangle.exe --adapter 1 --output render_gpu1.png\n"
        L"  HelloTriangle.exe --adapter 0 --output gpu0.png --width 1920 --height 1080\n",
        exe);
}

// ---------------------------------------------------------------------------
// ListAdapters — enumerate and print all hardware DXGI adapters
// ---------------------------------------------------------------------------
static void ListAdapters()
{
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        wprintf(L"Error: failed to create DXGI factory.\n");
        return;
    }

    wprintf(L"Available GPUs:\n");

    ComPtr<IDXGIAdapter1> adapter;
    int idx = 0;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);

        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            continue;  // skip WARP software adapter

        wprintf(L"  GPU %d: %s\n"
                L"         VRAM: %zu MB  |  Shared: %zu MB\n",
                idx,
                desc.Description,
                desc.DedicatedVideoMemory  / (1024 * 1024),
                desc.SharedSystemMemory    / (1024 * 1024));
        ++idx;
    }

    if (idx == 0)
        wprintf(L"  (no hardware adapters found)\n");
}

// ---------------------------------------------------------------------------
// Win32 window procedure
// ---------------------------------------------------------------------------
static D3D12HelloTriangle* g_app = nullptr;

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) PostQuitMessage(0);
        return 0;

    case WM_PAINT:
        if (g_app) g_app->OnRender();
        ValidateRect(hWnd, nullptr);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// WinMain
// ---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    // Attach to the parent console (PowerShell / cmd) so wprintf output is visible.
    if (AttachConsole(ATTACH_PARENT_PROCESS))
    {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }

    AppConfig cfg = ParseCommandLine();

    // ---- --help ----
    if (cfg.help)
    {
        PrintUsage(L"HelloTriangle.exe");
        return 0;
    }

    // ---- --list-adapters ----
    if (cfg.listAdapters)
    {
        ListAdapters();
        fflush(stdout);
        return 0;
    }

    // ---- Register window class ----
    WNDCLASSEX wc      = {};
    wc.cbSize          = sizeof(WNDCLASSEX);
    wc.style           = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc     = WindowProc;
    wc.hInstance       = hInstance;
    wc.hCursor         = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground   = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName   = L"D3D12HelloTriangle";
    RegisterClassEx(&wc);

    // Adjust window rect to account for borders, so the client area is exactly
    // cfg.width x cfg.height.
    RECT r = { 0, 0, (LONG)cfg.width, (LONG)cfg.height };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);

    const bool headless = !cfg.outputPath.empty();

    HWND hWnd = CreateWindowEx(
        0,
        L"D3D12HelloTriangle",
        L"Hello Triangle — Direct3D 12",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        r.right - r.left,
        r.bottom - r.top,
        nullptr, nullptr, hInstance, nullptr);

    if (!hWnd)
    {
        wprintf(L"Error: CreateWindowEx failed (0x%08X)\n", GetLastError());
        return 1;
    }

    // ---- Create and initialise the renderer ----
    try
    {
        D3D12HelloTriangle app(cfg.width, cfg.height, cfg.adapterIndex, cfg.outputPath);
        g_app = &app;
        app.OnInit(hWnd);

        // Show window only in interactive mode (not when just capturing a PNG).
        if (!headless)
            ShowWindow(hWnd, nCmdShow);

        // ---- Message / render loop ----
        MSG msg = {};
        while (msg.message != WM_QUIT)
        {
            if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            else
            {
                app.OnRender();

                // In capture mode, quit immediately after the frame is saved.
                if (app.IsCaptureDone())
                    PostQuitMessage(0);
            }
        }

        app.OnDestroy();
        g_app = nullptr;
        fflush(stdout);
        return static_cast<int>(msg.wParam);
    }
    catch (const std::exception& e)
    {
        // Show error in both a message box (GUI) and the console.
        const std::string what = e.what();
        std::wstring wmsg(what.begin(), what.end());
        MessageBoxW(nullptr, wmsg.c_str(), L"HelloTriangle — Fatal Error", MB_ICONERROR | MB_OK);
        wprintf(L"Fatal error: %S\n", e.what());
        fflush(stdout);
        return 1;
    }
}
