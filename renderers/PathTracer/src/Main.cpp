#include "stdafx.h"
#include "D3D12PathTracer.h"
#include <shellapi.h>

// ---------------------------------------------------------------------------
// AppConfig
// ---------------------------------------------------------------------------
struct AppConfig
{
    UINT         width        = 1280;
    UINT         height       = 720;
    int          adapterIndex = 0;
    std::wstring outputPath;
    bool         listAdapters = false;
    bool         help         = false;
};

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
        auto nextStr = [&]() -> std::wstring { return (i + 1 < argc) ? argv[++i] : L""; };
        auto nextInt = [&]() -> int          { return _wtoi(nextStr().c_str()); };

        if      (arg == L"--adapter"  || arg == L"-a") cfg.adapterIndex = nextInt();
        else if (arg == L"--output"   || arg == L"-o") cfg.outputPath   = nextStr();
        else if (arg == L"--width")                     cfg.width        = (UINT)nextInt();
        else if (arg == L"--height")                    cfg.height       = (UINT)nextInt();
        else if (arg == L"--list-adapters" || arg == L"-l") cfg.listAdapters = true;
        else if (arg == L"--help"     || arg == L"-h") cfg.help = true;
    }
    LocalFree(argv);
    return cfg;
}

static void PrintUsage(const wchar_t* exe)
{
    wprintf(
        L"Usage: %s [options]\n"
        L"\n"
        L"Renders a Cornell box path-tracer scene and saves a PNG.\n"
        L"Uses vendor-specific float math (sin/pow/sqrt) to amplify GPU differences.\n"
        L"\n"
        L"Options:\n"
        L"  --adapter   N          Select GPU by index (default: 0)\n"
        L"  --output    path.png   Save result PNG and exit\n"
        L"  --width     pixels     Render width  (default: screen width)\n"
        L"  --height    pixels     Render height (default: screen height)\n"
        L"  --list-adapters        Print available GPUs and exit\n"
        L"  --help                 Show this help\n"
        L"\n"
        L"Example:\n"
        L"  PathTracer.exe --list-adapters\n"
        L"  PathTracer.exe --adapter 0 --output pt_gpu0.png\n"
        L"  PathTracer.exe --adapter 1 --output pt_gpu1.png\n",
        exe);
}

static void ListAdapters()
{
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;

    ComPtr<IDXGIAdapter1> adapter;
    int idx = 0;
    wprintf(L"Available GPU adapters:\n");
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        wprintf(L"  [%d] %s  (VRAM: %zu MB)\n",
            idx, desc.Description,
            desc.DedicatedVideoMemory / (1024 * 1024));
        ++idx;
    }
}

// ---------------------------------------------------------------------------
// Entry point — console application (no window needed)
// ---------------------------------------------------------------------------
int main()
{
    // Attach to parent console so `& PathTracer.exe` output is visible in PowerShell
    AttachConsole(ATTACH_PARENT_PROCESS);

    AppConfig cfg = ParseCommandLine();

    if (cfg.help)
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        PrintUsage(argc > 0 ? argv[0] : L"PathTracer.exe");
        if (argv) LocalFree(argv);
        return 0;
    }
    if (cfg.listAdapters)
    {
        ListAdapters();
        return 0;
    }
    if (cfg.outputPath.empty())
    {
        wprintf(L"[PathTracer] No --output specified. Use --help for usage.\n");
        wprintf(L"Example: PathTracer.exe --adapter 0 --output pt_gpu0.png\n");
        return 0;
    }

    try
    {
        D3D12PathTracer pt(cfg.width, cfg.height, cfg.adapterIndex, cfg.outputPath);
        pt.Run();
    }
    catch (const std::exception& e)
    {
        fprintf(stderr, "[PathTracer] Error: %s\n", e.what());
        return 1;
    }
    return 0;
}
