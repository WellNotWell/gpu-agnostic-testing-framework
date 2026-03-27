#pragma once

#include "image.h"
#include <string>

struct FlipResult {
    // Per-pixel FLIP error heatmap
    Image errorMap;

    // Mean FLIP error across all pixels, in [0, 1]
    float meanError = 0.0f;

    // Similarity
    float similarityPercent = 0.0f;
};

struct FlipOptions {
    // Pixels-per-degree: set this directly
    // When <= 0, PPD is computed from the monitor parameters below
    float ppd = 0.0f;

    // Monitor / display parameters — used only when ppd <= 0.
    float monitorDistance = 0.7f;  // metres  — viewer distance
    float monitorWidth = 0.7f;     // metres  — physical display width
    int monitorResWidth = 3840;    // pixels  — display horizontal resolution

    // Whether to produce the error visualisation map
    bool computeErrorMap = false;

    // HDR evaluation mode
    bool hdr = false;

    // LDR evaluation mode
    bool ldr = false;
};

FlipResult computeFLIP(const Image& test, const Image& reference, const FlipOptions& opts = FlipOptions{});
