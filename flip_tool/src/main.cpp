#include "image.h"
#include "flip_api.h"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <stdexcept>
#include <unordered_map>

// ============================================================================
//  CLI Argument Parser
// ============================================================================
struct Args
{
    std::string testPath;
    std::string referencePath;
    std::string outputDiffPath;   // empty = no diff image

    float threshold   = 0.95f;   // similarity required to call MATCH (0–1)
    bool  printRaw    = false;    // --print-raw: also print raw mean FLIP error
    bool  hdr         = false;    // --hdr: force HDR evaluation
    bool  ldr         = false;    // --ldr: force LDR evaluation (overrides auto and --hdr)
    bool  help        = false;

    // Pixels-per-degree override (0 = compute from monitor params)
    // NVIDIA FLIP tool default is 67.0 ppd.
    float ppd = 0.0f;

    // Display / monitor parameters (used only when ppd == 0)
    float monitorDistance = 0.7f;
    float monitorWidth    = 0.7f;
    int   monitorResWidth = 3840;
};

static void printUsage(const char* argv0)
{
    std::cout <<
        "Usage: " << argv0 << " --test <path> --reference <path> [options]\n"
        "\n"
        "Required:\n"
        "  --test      <path>    Path to test image (PNG, BMP, TGA, EXR, or HDR)\n"
        "  --reference <path>    Path to reference image (PNG, BMP, TGA, EXR, or HDR)\n"
        "\n"
        "Options:\n"
        "  --threshold <value>   Similarity threshold in [0,1] for MATCH decision\n"
        "                        (default: 0.95, i.e. 95%)\n"
        "  --output-diff <path>  Save FLIP error heatmap to this PNG file\n"
        "  --print-raw           Also print mean FLIP error value in [0,1]\n"
        "  --hdr                 Force HDR evaluation (exposure-sweep comparison).\n"
        "                        By default this is AUTO: HDR mode is enabled\n"
        "                        automatically when any pixel value exceeds 1.0,\n"
        "                        which happens whenever .exr files with HDR content\n"
        "                        are loaded. Use this flag only to force HDR on\n"
        "                        images whose values are already in [0, 1].\n"
        "  --ldr                 Force LDR evaluation (single sRGB comparison).\n"
        "                        Overrides --hdr and auto-detection. Pixel values\n"
        "                        above 1.0 are clamped. Useful to demonstrate that\n"
        "                        HDR images look identical under LDR FLIP.\n"
        "  --ppd <value>         Pixels per degree (default: auto from monitor params)\n"
        "                        NVIDIA FLIP tool default is 67.0 -- use this to match\n"
        "  --monitor-distance <m>  Viewer distance in metres (default: 0.7)\n"
        "  --monitor-width    <m>  Display physical width in metres (default: 0.7)\n"
        "  --monitor-res-w  <px>  Display horizontal resolution (default: 3840)\n"
        "  --help                Show this help\n"
        "\n"
        "Example:\n"
        "  flip_tool --test test.png --reference ref.png --threshold 0.95\n"
        "\n"
        "Output:\n"
        "  Similarity: 96.3%\n"
        "  Result: MATCH\n";
}

static Args parseArgs(int argc, char* argv[])
{
    Args args;

    if (argc < 2)
    {
        args.help = true;
        return args;
    }

    int i = 0;
    auto nextArg = [&](const std::string& name) -> std::string {
        if (i + 1 >= argc)
            throw std::runtime_error("Missing value for " + name);
        return argv[++i];
    };

    using Handler = std::function<void()>;
    const std::unordered_map<std::string, Handler> table = {
        { "--help",             [&]{ args.help = true; } },
        { "-h",                 [&]{ args.help = true; } },
        { "--test",             [&]{ args.testPath        = nextArg("--test"); } },
        { "--reference",        [&]{ args.referencePath   = nextArg("--reference"); } },
        { "--output-diff",      [&]{ args.outputDiffPath  = nextArg("--output-diff"); } },
        { "--print-raw",        [&]{ args.printRaw        = true; } },
        { "--hdr",              [&]{ args.hdr             = true; } },
        { "--ldr",              [&]{ args.ldr             = true; } },
        { "--ppd",              [&]{ args.ppd             = std::stof(nextArg("--ppd")); } },
        { "--monitor-distance", [&]{ args.monitorDistance = std::stof(nextArg("--monitor-distance")); } },
        { "--monitor-width",    [&]{ args.monitorWidth    = std::stof(nextArg("--monitor-width")); } },
        { "--monitor-res-w",    [&]{ args.monitorResWidth = std::stoi(nextArg("--monitor-res-w")); } },
        { "--threshold",        [&]{
            args.threshold = std::stof(nextArg("--threshold"));
            if (args.threshold < 0.0f || args.threshold > 1.0f)
                throw std::runtime_error("--threshold must be in [0.0, 1.0]");
        }},
    };

    for (i = 1; i < argc; ++i)
    {
        const std::string flag = argv[i];
        const auto it = table.find(flag);
        if (it == table.end())
            throw std::runtime_error("Unknown argument: " + flag +
                                     "\nRun with --help for usage.");
        it->second();
    }

    return args;
}

// ============================================================================
//  main
// ============================================================================
int main(int argc, char* argv[])
{
    Args args;
    try
    {
        args = parseArgs(argc, argv);
    }
    catch (const std::exception& e)
    {
        std::cerr << "Argument error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    if (args.help)
    {
        printUsage(argv[0]);
        return EXIT_SUCCESS;
    }

    if (args.testPath.empty() || args.referencePath.empty())
    {
        std::cerr << "Error: --test and --reference are required.\n";
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    // ------------------------------------------------------------------ //
    //  Load images                                                        //
    // ------------------------------------------------------------------ //
    Image testImg, refImg;
    try
    {
        testImg = args.hdr ? loadImageHDR(args.testPath)      : loadImageAuto(args.testPath);
        refImg  = args.hdr ? loadImageHDR(args.referencePath) : loadImageAuto(args.referencePath);
    }
    catch (const std::exception& e)
    {
        std::cerr << "Image load error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    // ------------------------------------------------------------------ //
    //  Run FLIP                                                           //
    // ------------------------------------------------------------------ //
    FlipOptions opts;
    opts.ppd             = args.ppd;
    opts.monitorDistance = args.monitorDistance;
    opts.monitorWidth    = args.monitorWidth;
    opts.monitorResWidth = args.monitorResWidth;
    opts.computeErrorMap = !args.outputDiffPath.empty();
    opts.hdr             = args.hdr;
    opts.ldr             = args.ldr;

    FlipResult result;
    try
    {
        result = computeFLIP(testImg, refImg, opts);
    }
    catch (const std::exception& e)
    {
        std::cerr << "FLIP computation error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    // ------------------------------------------------------------------ //
    //  Output                                                             //
    // ------------------------------------------------------------------ //
    // Fix output precision to one decimal place for similarity percentage
    std::cout.setf(std::ios::fixed);
    std::cout.precision(1);

    std::cout << "Similarity: " << result.similarityPercent << "%\n";

    if (args.printRaw)
    {
        std::cout.precision(6);
        std::cout << "Mean FLIP error: " << result.meanError << "\n";
        std::cout.precision(1);
    }

    const bool isMatch = (result.similarityPercent / 100.0f) >= args.threshold;
    std::cout << "Result: " << (isMatch ? "MATCH" : "DIFFERENT") << "\n";

    // ------------------------------------------------------------------ //
    //  Optionally save diff image                                         //
    // ------------------------------------------------------------------ //
    if (!args.outputDiffPath.empty())
    {
        try
        {
            saveImage(args.outputDiffPath, result.errorMap);
            std::cout << "Diff image saved to: " << args.outputDiffPath << "\n";
        }
        catch (const std::exception& e)
        {
            std::cerr << "Warning: could not save diff image: " << e.what() << "\n";
            // Non-fatal — still return based on FLIP result
        }
    }

    // Exit 0 = MATCH, 1 = DIFFERENT  (useful for scripting / CI)
    return isMatch ? EXIT_SUCCESS : EXIT_FAILURE;
}
