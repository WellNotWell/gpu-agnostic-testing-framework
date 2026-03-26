#pragma once

#include "image.h"
#include <string>

// ----------------------------------------------------------------------------
// FLIP Metric — wraps the official NVIDIA FLIP implementation:
//   "FLIP: A Difference Evaluator for Alternating Images"
//   Andersson et al., HPG 2020 / ACM ToG 2020
//   https://github.com/NVlabs/flip
//
// Uses cpp/FLIP.h from the NVlabs/flip repository directly.
// CPU-only (no CUDA): just include the header with no __CUDACC__ defined.
// ----------------------------------------------------------------------------

struct FlipResult
{
    // Per-pixel FLIP error heatmap (only populated when computeErrorMap = true)
    Image errorMap;

    // Mean FLIP error across all pixels, in [0, 1].
    float meanError = 0.0f;

    // Similarity defined as (1 - meanError) * 100  →  [0, 100] %
    float similarityPercent = 0.0f;
};

struct FlipOptions
{
    // Pixels-per-degree: set this directly (matches --pixels-per-degree in the
    // NVIDIA FLIP tool; their default is 67.0).
    // When <= 0, PPD is computed from the monitor parameters below.
    float ppd             = 0.0f;

    // Monitor / display parameters — used only when ppd <= 0.
    float monitorDistance  = 0.7f;   // metres  — viewer distance
    float monitorWidth     = 0.7f;   // metres  — physical display width
    int   monitorResWidth  = 3840;   // pixels  — display horizontal resolution

    // Whether to produce the error visualisation map (needed for --output-diff)
    bool  computeErrorMap  = false;
};

// Compute FLIP difference between two sRGB images of equal dimensions.
// Throws std::runtime_error if images differ in size.
FlipResult computeFLIP(const Image& test, const Image& reference,
                       const FlipOptions& opts = FlipOptions{});
