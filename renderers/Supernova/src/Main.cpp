#include "stdafx.h"
#include "D3D12Supernova.h"
#include <shellapi.h>

struct AppConfig
{
    UINT         width        = 1280;
    UINT         height       = 720;
    int          adapterIdx   = 0;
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
        auto nStr = [&]() -> std::wstring { return (i + 1 < argc) ? argv[++i] : L""; };
        auto nInt = [&]() -> int          { return _wtoi(nStr().c_str()); };

        if      (arg == L"--adapter"  || arg == L"-a") cfg.adapterIdx  = nInt();
        else if (arg == L"--output"   || arg == L"-o") cfg.outputPath  = nStr();
        else if (arg == L"--width")                    cfg.width       = (UINT)nInt();
        else if (arg == L"--height")                   cfg.height      = (UINT)nInt();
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
        L"Supernova — HDR Clipping Exploit renderer.\n"
        L"The floor emits [200, 10 000] nit based on a vendor-specific FP hash\n"
        L"of the ray direction.  Both values clip to white on any SDR display.\n"
        L"FLIP auto-detects HDR mode from values > 1.0 and reports DIFFERENT.\n"
        L"\n"
        L"Output: OpenEXR (.exr) — raw linear float32, no tone-mapping.\n"
        L"        Load with: flip_tool --test a.exr --reference b.exr\n"
        L"        HDR mode is triggered automatically (values >> 1.0).\n"
        L"\n"
        L"Options:\n"
        L"  --adapter N      Select GPU index (default: 0)\n"
        L"  --output file    EXR output path (default: supernova_output.exr)\n"
        L"  --width px       Render width  (default: screen width)\n"
        L"  --height px      Render height (default: screen height)\n"
        L"  --list-adapters  Print available GPUs\n"
        L"  --help           Show this help\n",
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
        adapter.Reset();
    }
}

int wmain()
{
    AppConfig cfg = ParseCommandLine();

    if (cfg.help)
    {
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), nullptr);
        PrintUsage(argv ? argv[0] : L"Supernova.exe");
        return 0;
    }
    if (cfg.listAdapters) { ListAdapters(); return 0; }

    if (cfg.outputPath.empty())
        cfg.outputPath = L"supernova_output.exr";

    try
    {
        D3D12Supernova renderer(cfg.width, cfg.height,
                                 cfg.adapterIdx, cfg.outputPath);
        renderer.Run();
        wprintf(L"Done. Output: %s\n", cfg.outputPath.c_str());
    }
    catch (const std::exception& e)
    {
        fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
    return 0;
}
