#include "flip2_api.h"
#include "image.h"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

struct Args {
    std::string testPath;
    std::string referencePath;
    std::string outputDiffPath;

    float threshold = 0.95f;
    float maxAnomalies = 3.0f;
    DecisionMode decisionMode = DecisionMode::AND;

    bool printRaw = false;
    bool hdr = false;
    bool ldr = false;
    bool help = false;

    float ppd = 0.0f;

    float monitorDistance = 0.7f;
    float monitorWidth = 0.7f;
    int monitorResWidth = 3840;

    // Tone-mapping pre-process for HDR images
    bool tonemap = false;
};

static void printUsage(const char* argv0) {
    std::cout << "Usage: " << argv0
              << " --test <path> --reference <path> [options]\n"
                 "\n"
                 "Required:\n"
                 "  --test      <path>    Path to test image (PNG, BMP, TGA, EXR, or HDR)\n"
                 "  --reference <path>    Path to reference image (PNG, BMP, TGA, EXR, or HDR)\n"
                 "\n"
                 "Decision Options:\n"
                 "  --decision-mode <mode>  Logic for MATCH. Modes: OR (default), AND, SIMILARITY, ANOMALY\n"
                 "  --threshold <value>     Similarity threshold in [0,1] (default: 0.95)\n"
                 "  --max-anomalies <%>     Max allowed statistical anomalies in % (default: 3.0)\n"
                 "\n"
                 "Options:\n"
                 "  --output-diff <path>  Save FLIP2 error heatmap to this PNG file\n"
                 "  --print-raw           Also print mean FLIP2 error value in [0,1]\n"
                 "  --hdr                 Force HDR evaluation (exposure-sweep comparison)\n"
                 "  --ldr                 Force LDR evaluation\n"
                 "  --tonemap             Apply ACES filmic tone-mapping before FLIP\n"
                 "  --help                Show this help\n";
}

static Args parseArgs(int argc, char* argv[]) {
    Args args;

    if (argc < 2) {
        args.help = true;
        return args;
    }

    int i = 0;
    auto nextArg = [&](const std::string& name) -> std::string {
        if (i + 1 >= argc) throw std::runtime_error("Missing value for " + name);
        return argv[++i];
    };

    using Handler = std::function<void()>;
    const std::unordered_map<std::string, Handler> table = {
        { "--help", [&] { args.help = true; } },
        { "-h", [&] { args.help = true; } },
        { "--test", [&] { args.testPath = nextArg("--test"); } },
        { "--reference", [&] { args.referencePath = nextArg("--reference"); } },
        { "--output-diff", [&] { args.outputDiffPath = nextArg("--output-diff"); } },
        { "--print-raw", [&] { args.printRaw = true; } },
        { "--hdr", [&] { args.hdr = true; } },
        { "--ldr", [&] { args.ldr = true; } },
        { "--ppd", [&] { args.ppd = std::stof(nextArg("--ppd")); } },
        { "--monitor-distance", [&] { args.monitorDistance = std::stof(nextArg("--monitor-distance")); } },
        { "--monitor-width", [&] { args.monitorWidth = std::stof(nextArg("--monitor-width")); } },
        { "--monitor-res-w", [&] { args.monitorResWidth = std::stoi(nextArg("--monitor-res-w")); } },
        { "--tonemap", [&] { args.tonemap = true; } },
        { "--threshold",
                [&] {
                    args.threshold = std::stof(nextArg("--threshold"));
                    if (args.threshold < 0.0f || args.threshold > 1.0f)
                        throw std::runtime_error("--threshold must be in [0.0, 1.0]");
                } },
        { "--max-anomalies",
                [&] {
                    args.maxAnomalies = std::stof(nextArg("--max-anomalies"));
                    if (args.maxAnomalies < 0.0f || args.maxAnomalies > 100.0f) {
                        throw std::runtime_error("--max-anomalies must be a percentage between 0.0 and 100.0");
                    }
                } },
        { "--decision-mode",
                [&] {
                    std::string mode = nextArg("--decision-mode");
                    if (mode == "OR") args.decisionMode = DecisionMode::OR;
                    else if (mode == "AND")
                        args.decisionMode = DecisionMode::AND;
                    else if (mode == "SIMILARITY")
                        args.decisionMode = DecisionMode::SIMILARITY;
                    else if (mode == "ANOMALY")
                        args.decisionMode = DecisionMode::ANOMALY;
                    else
                        throw std::runtime_error("Invalid decision mode. Use: OR, AND, SIMILARITY, ANOMALY");
                } },
    };

    for (i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        const auto it = table.find(flag);
        if (it == table.end()) throw std::runtime_error("Unknown argument: " + flag + "\nRun with --help for usage.");
        it->second();
    }

    return args;
}

int main(int argc, char* argv[]) {
    Args args;
    try {
        args = parseArgs(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Argument error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    if (args.help) {
        printUsage(argv[0]);
        return EXIT_SUCCESS;
    }

    bool hasThresh = false, hasAnom = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--threshold") hasThresh = true;
        if (std::string(argv[i]) == "--max-anomalies") hasAnom = true;
    }

    if (args.decisionMode == DecisionMode::OR || args.decisionMode == DecisionMode::AND) {
        if (!hasThresh && !hasAnom) {
            std::cout << "[Info] Using default parameters for combined mode (Threshold: 0.95, Anomalies: 3.0%).\n";
        } else if (!hasThresh) {
            std::cerr << "[Warning] You provided --max-anomalies but forgot --threshold. Using default (0.95).\n";
        } else if (!hasAnom) {
            std::cerr << "[Warning] You provided --threshold but forgot --max-anomalies. Using default (3.0).\n";
        }
    } else if (args.decisionMode == DecisionMode::SIMILARITY) {
        if (hasAnom) std::cerr << "[Warning] --max-anomalies is ignored in SIMILARITY mode.\n";
        if (!hasThresh) std::cout << "[Info] Using default --threshold 0.95.\n";
    } else if (args.decisionMode == DecisionMode::ANOMALY) {
        if (hasThresh) std::cerr << "[Warning] --threshold is ignored in ANOMALY mode.\n";
        if (!hasAnom) std::cout << "[Info] Using default --max-anomalies 3.0.\n";
    }

    if (args.testPath.empty() || args.referencePath.empty()) {
        std::cerr << "Error: --test and --reference are required.\n";
        printUsage(argv[0]);
        return EXIT_FAILURE;
    }

    Image testImg, refImg;
    try {
        testImg = args.hdr ? loadImageHDR(args.testPath) : loadImageAuto(args.testPath);
        refImg = args.hdr ? loadImageHDR(args.referencePath) : loadImageAuto(args.referencePath);
    } catch (const std::exception& e) {
        std::cerr << "Image load error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    const bool hasHDR = [&] {
        for (float v: testImg.pixels)
            if (v > 1.0f + 1e-4f) return true;
        for (float v: refImg.pixels)
            if (v > 1.0f + 1e-4f) return true;
        return false;
    }();

    if (args.tonemap && !hasHDR) {
        std::cerr << "Warning: --tonemap ignored — images contain no HDR values (all pixels <= 1.0).\n";
        args.tonemap = false;
    }

    FlipOptions opts;
    opts.ppd = args.ppd;
    opts.monitorDistance = args.monitorDistance;
    opts.monitorWidth = args.monitorWidth;
    opts.monitorResWidth = args.monitorResWidth;
    opts.computeErrorMap = !args.outputDiffPath.empty();
    opts.hdr = args.hdr;
    opts.ldr = args.ldr;
    opts.tonemap = args.tonemap;

    FlipResult result;
    try {
        result = computeFLIP(testImg, refImg, opts);
    } catch (const std::exception& e) {
        std::cerr << "FLIP2 computation error: " << e.what() << "\n";
        return EXIT_FAILURE;
    }

    std::cout.setf(std::ios::fixed);
    std::cout.precision(1);

    std::cout << "Similarity: " << result.similarityPercent << "%\n";

    if (args.printRaw) {
        std::cout.precision(6);
        std::cout << "Mean FLIP2 error: " << result.meanError << "\n";
        std::cout.precision(1);
    }

    std::cout << "--- Statistical Outlier Analysis (Median + MAD) ---\n";
    std::cout << "  Median Error:                 " << result.medianError << "\n";
    std::cout << "  MAD (raw):                    " << result.mad << "\n";
    std::cout << "  MAD-based Sigma:              " << result.stdDev << "\n";
    std::cout << "  Auto Anomaly Threshold:       > " << result.autoPixelThreshold << "\n";
    std::cout << "  Anomalous Pixels Detected:    " << result.failedPixelsPercent << "% (" << result.failedPixelCount
              << " px)\n";
    std::cout << "----------------------------------------------------\n";

    bool passBySimilarity = (result.similarityPercent / 100.0f) >= args.threshold;
    bool passByAnomalies = (result.failedPixelsPercent <= args.maxAnomalies);
    bool isMatch = false;
    std::string matchReason;

    auto fmt = [](float v) {
        std::stringstream ss;
        ss << v;
        return ss.str();
    };

    switch (args.decisionMode) {
        case DecisionMode::OR:
            isMatch = passBySimilarity || passByAnomalies;
            if (isMatch)
                matchReason = passBySimilarity ? "(Similarity >= " + fmt(args.threshold * 100.0f) + "%)"
                                               : "(Anomalies <= " + fmt(args.maxAnomalies) + "%)";
            break;
        case DecisionMode::AND:
            isMatch = passBySimilarity && passByAnomalies;
            if (isMatch) matchReason = "(Passed BOTH criteria)";
            break;
        case DecisionMode::SIMILARITY:
            isMatch = passBySimilarity;
            if (isMatch) matchReason = "(Strict Similarity Mode)";
            break;
        case DecisionMode::ANOMALY:
            isMatch = passByAnomalies;
            if (isMatch) matchReason = "(Strict Anomaly Mode)";
            break;
    }

    std::cout << "Result: " << (isMatch ? "MATCH" : "DIFFERENT");
    if (isMatch) {
        std::cout << " " << matchReason << "\n";
    } else {
        std::cout << " (Failed criteria for selected mode)\n";
    }

    if (!args.outputDiffPath.empty()) {
        try {
            saveImage(args.outputDiffPath, result.errorMap);
            std::cout << "Diff image saved to: " << args.outputDiffPath << "\n";
        } catch (const std::exception& e) {
            std::cerr << "Warning: could not save diff image: " << e.what() << "\n";
        }
    }

    // Exit 0 = MATCH, 1 = DIFFERENT
    return isMatch ? EXIT_SUCCESS : EXIT_FAILURE;
}
