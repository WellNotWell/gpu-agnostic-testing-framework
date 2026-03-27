#pragma once

#include "image.h"
#include <string>

struct FlipResult {
    // Per-pixel FLIP2 error heatmap
    Image errorMap;

    // Mean FLIP2 error across all pixels, in [0, 1]
    float meanError = 0.0f;

    // Similarity
    float similarityPercent = 0.0f;
};

struct FlipOptions {
    // Pixels-per-degree
    // When <= 0, computed from the monitor parameters below
    float ppd = 0.0f;

    // Monitor parameters — used only when ppd <= 0
    float monitorDistance = 0.7f;  // metres
    float monitorWidth = 0.7f;     // metres
    int monitorResWidth = 3840;    // pixels

    // Produce the per-pixel heatmap
    bool computeErrorMap = false;

    // HDR evaluation mode
    bool hdr = false;

    // LDR evaluation mode
    bool ldr = false;

    // Tone-mapping pre-process: apply ACES filmic tone-mapping to convert
    // HDR linear values to SDR [0,1] before running FLIP, so the comparison
    // reflects what a user sees on a standard SDR display
    bool tonemap = false;
};

FlipResult computeFLIP(const Image& test, const Image& reference, const FlipOptions& opts = FlipOptions{});
