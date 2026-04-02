#include "D3D12ToxicShadows.h"
#include <shellapi.h>

struct AppConfig {
    UINT width = 1280;
    UINT height = 720;
    int adapterIdx = 0;
    std::wstring outputPath;
    bool listAdapters = false;
    bool help = false;
};

static AppConfig ParseCommandLine() {
    AppConfig cfg;
    {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
            cfg.width = dm.dmPelsWidth;
            cfg.height = dm.dmPelsHeight;
        }
    }
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return cfg;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        auto nStr = [&]() -> std::wstring { return (i + 1 < argc) ? argv[++i] : L""; };
        auto nInt = [&]() -> int { return _wtoi(nStr().c_str()); };

        if (arg == L"--adapter" || arg == L"-a") cfg.adapterIdx = nInt();
        else if (arg == L"--output" || arg == L"-o")
            cfg.outputPath = nStr();
        else if (arg == L"--width")
            cfg.width = static_cast<UINT>(nInt());
        else if (arg == L"--height")
            cfg.height = static_cast<UINT>(nInt());
        else if (arg == L"--list-adapters" || arg == L"-l")
            cfg.listAdapters = true;
        else if (arg == L"--help" || arg == L"-h")
            cfg.help = true;
    }
    LocalFree(argv);
    return cfg;
}

static void PrintUsage(const wchar_t* exe) {
    wprintf(L"Usage: %s [options]\n"
            L"\n"
            L"ToxicShadows — Hardware Divergence Test renderer.\n"
            L"Raymarched SDF scene with a chaos loop that amplifies vendor-specific\n"
            L"FP differences into a visible isoluminant green shift in deep shadows.\n"
            L"\n"
            L"Output: PNG (gamma-corrected, 8-bit sRGB).\n"
            L"\n"
            L"Options:\n"
            L"  --adapter N      Select GPU index (default: 0)\n"
            L"  --output file    PNG output path (default: toxicshadows_output.png)\n"
            L"  --width px       Render width  (default: screen width)\n"
            L"  --height px      Render height (default: screen height)\n"
            L"  --list-adapters  Print available GPUs\n"
            L"  --help           Show this help\n",
            exe);
}

static void ListAdapters() {
    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
    ComPtr<IDXGIAdapter1> adapter;
    int idx = 0;
    wprintf(L"Available GPU adapters:\n");
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc;
        adapter->GetDesc1(&desc);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
            adapter.Reset();
            continue;
        }
        wprintf(L"  [%d] %s  (VRAM: %zu MB)\n", idx, desc.Description, desc.DedicatedVideoMemory / (1024 * 1024));
        ++idx;
        adapter.Reset();
    }
}

int wmain() {
    AppConfig cfg = ParseCommandLine();

    if (cfg.help) {
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), nullptr);
        PrintUsage(argv ? argv[0] : L"ToxicShadows.exe");
        return 0;
    }
    if (cfg.listAdapters) {
        ListAdapters();
        return 0;
    }

    if (cfg.outputPath.empty()) cfg.outputPath = L"toxicshadows_output.png";

    try {
        D3D12ToxicShadows renderer(cfg.width, cfg.height, cfg.adapterIdx, cfg.outputPath);
        renderer.Run();
        wprintf(L"Done. Output: %s\n", cfg.outputPath.c_str());
    } catch (const std::exception& e) {
        fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
    return 0;
}
