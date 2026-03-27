#pragma once

#include "image.h"
#include <string>

// ----------------------------------------------------------------------------
// FLIP2 Metric — wraps the local FLIP_2.h implementation.
// CPU-only (no CUDA): FLIP_2.h is included without __CUDACC__ defined.
//
// Interface is identical to flip_tool/src/flip_api.h so both tools
// can be compared directly from scripts.
// ----------------------------------------------------------------------------

struct FlipResult {
    // Per-pixel FLIP2 error heatmap (jet-colourised, populated when computeErrorMap = true)
    Image errorMap;

    // Mean FLIP2 error across all pixels, in [0, 1].
    float meanError = 0.0f;

    // Similarity: (1 - meanError) * 100  ->  [0, 100] %
    float similarityPercent = 0.0f;
};

struct FlipOptions {
    // Pixels-per-degree (FLIP default: 67.0).
    // When <= 0, computed from the monitor parameters below.
    float ppd = 0.0f;

    // Monitor parameters — used only when ppd <= 0.
    float monitorDistance = 0.7f;  // metres
    float monitorWidth = 0.7f;     // metres
    int monitorResWidth = 3840;    // pixels

    // Produce the per-pixel heatmap (needed for --output-diff).
    bool computeErrorMap = false;

    // HDR evaluation mode.
    // false (default) = AUTO: HDR iff any pixel value exceeds 1.0.
    // true  = FORCE HDR: always use exposure-sweep comparison.
    bool hdr = false;

    // Force LDR evaluation regardless of pixel values or hdr flag.
    // Takes precedence over hdr and auto-detection.
    bool ldr = false;

    // Tone-mapping pre-process: apply ACES filmic tone-mapping to convert
    // HDR linear values to SDR [0,1] before running FLIP, so the comparison
    // reflects what a user sees on a standard SDR display.
    // When true the LDR FLIP path is always used after tone-mapping.
    bool tonemap = false;
};

// Compute FLIP2 difference between two sRGB (LDR) or linear (HDR) images of equal dimensions.
// Throws std::runtime_error if images differ in size.
FlipResult computeFLIP(const Image& test, const Image& reference, const FlipOptions& opts = FlipOptions{});
