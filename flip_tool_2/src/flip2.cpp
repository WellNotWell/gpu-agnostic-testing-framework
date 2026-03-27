#include "flip2_api.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

// FLIP_2.h local single-header implementation.
// Placed at: flip_tool_2/src/FLIP_2.h
// CPU-only: no CUDA headers, all __device__ paths compile out automatically.
// _USE_MATH_DEFINES is needed on MSVC for M_PI etc.
#define _USE_MATH_DEFINES
#include "FLIP_2.h"
#include <math.h>

static float monitorToPPD(float distance, float physWidth, int resWidth) {
    return FLIP::calculatePPD(distance, static_cast<float>(resWidth), physWidth);
}

// ---- Tone-mapping (ACES filmic, Narkowicz 2015) ----------------------------
// https://knarkowicz.wordpress.com/2016/01/06/aces-filmic-tone-mapping-curve/

static float acesTonemap(float x) {
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return std::max(0.0f, std::min(1.0f, (x * (a * x + b)) / (x * (c * x + d) + e)));
}

// Apply ACES tone-mapping to a FLIP image buffer in-place
static void applyTonemap(FLIP::image<FLIP::color3>& img, int W, int H) {
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            FLIP::color3 c = img.get(x, y);
            c.r = acesTonemap(c.r);
            c.g = acesTonemap(c.g);
            c.b = acesTonemap(c.b);
            img.set(x, y, c);
        }
    }
}

static void jetColor(float t, float& r, float& g, float& b) {
    t = std::max(0.0f, std::min(1.0f, t));
    r = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 3.0f)));
    g = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 2.0f)));
    b = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 1.0f)));
}

FlipResult computeFLIP(const Image& test, const Image& reference, const FlipOptions& opts) {
    if (test.width != reference.width || test.height != reference.height)
        throw std::runtime_error("Image dimensions do not match: test is " + std::to_string(test.width) + "x" +
                                 std::to_string(test.height) + ", reference is " + std::to_string(reference.width) +
                                 "x" + std::to_string(reference.height));

    const int W = test.width;
    const int H = test.height;

    // 1. Fill FLIP image buffers (alpha channel is dropped).
    FLIP::image<FLIP::color3> refImg(W, H);
    FLIP::image<FLIP::color3> tstImg(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            refImg.set(x, y, FLIP::color3(reference.at(x, y, 0), reference.at(x, y, 1), reference.at(x, y, 2)));
            tstImg.set(x, y, FLIP::color3(test.at(x, y, 0), test.at(x, y, 1), test.at(x, y, 2)));
        }

    // 2. Apply tone-mapping if requested.
    //    Tone-mapping converts linear HDR floats to SDR [0,1] so FLIP
    //    compares the perceptual result a viewer sees on an SDR display
    //    rather than raw floating-point values.
    //    After tone-mapping the images are in linear SDR — the LDR FLIP
    //    path is used and the sRGB-to-linear conversion is skipped.
    const bool tonemapped = opts.tonemap;
    if (tonemapped) {
        applyTonemap(refImg, W, H);
        applyTonemap(tstImg, W, H);
    }

    // 3. Decide LDR vs HDR path.
    //    Tone-mapped images are always treated as LDR (highest priority).
    //    opts.ldr = true  -> force LDR
    //    opts.hdr = true  -> force HDR (exposure-sweep)
    //    otherwise -> AUTO: use HDR iff any pixel value exceeds 1.0
    bool useHDR = false;
    if (tonemapped || opts.ldr) {
        useHDR = false;
    } else if (opts.hdr) {
        useHDR = true;
    } else {
        for (size_t i = 0; i < test.pixels.size() && !useHDR; ++i)
            if (test.pixels[i] > 1.0f + 1e-4f) useHDR = true;
        for (size_t i = 0; i < reference.pixels.size() && !useHDR; ++i)
            if (reference.pixels[i] > 1.0f + 1e-4f) useHDR = true;
    }

    // 4. LDR path: convert sRGB -> linear RGB (as the official FLIP tool does).
    //    HDR path: inputs are already linear float — skip sRGB conversion.
    //    Tone-mapped path: values are already linear SDR — also skip conversion.
    if (!useHDR && !tonemapped) {
        refImg.sRGBToLinearRGB();
        tstImg.sRGBToLinearRGB();
    }

    // 5. FLIP parameters.
    FLIP::Parameters params;
    params.PPD =
            (opts.ppd > 0.0f) ? opts.ppd : monitorToPPD(opts.monitorDistance, opts.monitorWidth, opts.monitorResWidth);

    // 6. Run FLIP_2 evaluation.
    // Signature in FLIP_2.h (overload 3):
    //   FLIP::evaluate(refImg, testImg, useHDR, params, errorMap)
    FLIP::image<float> errorMap(W, H, 0.0f);
    FLIP::evaluate(refImg, tstImg, useHDR, params, errorMap);

    // 7. Compute mean error from the per-pixel map.
    double sum = 0.0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) sum += errorMap.get(x, y);

    FlipResult result;
    result.meanError = static_cast<float>(sum / static_cast<double>(W * H));
    result.similarityPercent = (1.0f - result.meanError) * 100.0f;

    // 8. Colourised error map (only when --output-diff was specified).
    if (opts.computeErrorMap) {
        result.errorMap.width = W;
        result.errorMap.height = H;
        result.errorMap.pixels.resize(static_cast<size_t>(W) * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float t = errorMap.get(x, y);
                float r, g, b;
                jetColor(t, r, g, b);
                const int i = (y * W + x) * 4;
                result.errorMap.pixels[i + 0] = r;
                result.errorMap.pixels[i + 1] = g;
                result.errorMap.pixels[i + 2] = b;
                result.errorMap.pixels[i + 3] = 1.0f;
            }
    }
    return result;
}
