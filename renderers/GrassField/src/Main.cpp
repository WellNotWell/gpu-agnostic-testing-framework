#include "D3D12GrassField.h"
#include <shellapi.h>

struct AppConfig {
    UINT width = 1280;
    UINT height = 720;
    int adapterIdx = 0;
    std::wstring outputPath;
    bool help = false;
};

static AppConfig ParseCommandLine() {
    AppConfig cfg;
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
            cfg.width = nInt();
        else if (arg == L"--height")
            cfg.height = nInt();
    }
    LocalFree(argv);
    return cfg;
}

int main() {
    AttachConsole(ATTACH_PARENT_PROCESS);
    AppConfig cfg = ParseCommandLine();
    if (cfg.outputPath.empty()) cfg.outputPath = L"grass.png";
    try {
        D3D12GrassField app(cfg.width, cfg.height, cfg.adapterIdx, cfg.outputPath);
        app.Run();
    } catch (const std::exception& e) {
        fprintf(stderr, "ERROR: %s\n", e.what());
        return 1;
    }
    return 0;
}