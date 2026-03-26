#include "flip_api.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

// NVIDIA FLIP official single-header implementation.
// Source: https://github.com/NVlabs/flip  (src/cpp/FLIP.h)
// CPU-only: no CUDA headers, all GPU paths compile out automatically.
// Note: included via nvidia_FLIP_impl.h to avoid Windows case-insensitive
// filename collision between our flip.h / flip_api.h and NVIDIA's FLIP.h.
#define _USE_MATH_DEFINES
#include <math.h>
#include "nvidia_FLIP_impl.h"

static float monitorToPPD(float distance, float physWidth, int resWidth)
{
    return FLIP::calculatePPD(distance, static_cast<float>(resWidth), physWidth);
}

static void jetColor(float t, float& r, float& g, float& b)
{
    t = std::max(0.0f, std::min(1.0f, t));
    r = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 3.0f)));
    g = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 2.0f)));
    b = std::min(1.0f, std::max(0.0f, 1.5f - std::abs(4.0f * t - 1.0f)));
}

FlipResult computeFLIP(const Image& test, const Image& reference,
                       const FlipOptions& opts)
{
    if (test.width != reference.width || test.height != reference.height)
        throw std::runtime_error(
            "Image dimensions do not match: test is " +
            std::to_string(test.width) + "x" + std::to_string(test.height) +
            ", reference is " +
            std::to_string(reference.width) + "x" + std::to_string(reference.height));

    const int W = test.width;
    const int H = test.height;

    // 1. Fill FLIP images (alpha channel is dropped).
    FLIP::image<FLIP::color3> refImg(W, H);
    FLIP::image<FLIP::color3> tstImg(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            refImg.set(x, y, FLIP::color3(reference.at(x,y,0), reference.at(x,y,1), reference.at(x,y,2)));
            tstImg.set(x, y, FLIP::color3(test.at(x,y,0),      test.at(x,y,1),      test.at(x,y,2)));
        }

    // 2. Decide LDR vs HDR path.
    //    opts.ldr = true  → force LDR (highest priority, overrides hdr and auto)
    //    opts.hdr = true  → force HDR (exposure-sweep)
    //    otherwise → AUTO: use HDR iff any pixel value exceeds 1.0
    bool useHDR = false;
    if (opts.ldr)
    {
        useHDR = false;   // forced LDR — ignore pixel values and --hdr
    }
    else if (opts.hdr)
    {
        useHDR = true;
    }
    else
    {
        for (size_t i = 0; i < test.pixels.size() && !useHDR; ++i)
            if (test.pixels[i] > 1.0f + 1e-4f) useHDR = true;
        for (size_t i = 0; i < reference.pixels.size() && !useHDR; ++i)
            if (reference.pixels[i] > 1.0f + 1e-4f) useHDR = true;
    }

    // 3. LDR path: convert sRGB -> linear RGB (as the official FLIP tool does).
    //    HDR path: inputs are already linear float — skip sRGB conversion.
    if (!useHDR)
    {
        refImg.sRGBToLinearRGB();
        tstImg.sRGBToLinearRGB();
    }

    // 4. FLIP parameters.
    FLIP::Parameters params;
    params.PPD = (opts.ppd > 0.0f)
        ? opts.ppd
        : monitorToPPD(opts.monitorDistance, opts.monitorWidth, opts.monitorResWidth);

    // 5. Run FLIP. HDR path uses exposure-sweep comparison.
    FLIP::image<float> errorMap(W, H, 0.0f);
    FLIP::evaluate(refImg, tstImg, useHDR, params, errorMap);

    // 6. Compute mean error from the per-pixel map.
    double sum = 0.0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            sum += errorMap.get(x, y);

    FlipResult result;
    result.meanError         = static_cast<float>(sum / static_cast<double>(W * H));
    result.similarityPercent = (1.0f - result.meanError) * 100.0f;

    // 6. Colorised error map (only when --output-diff was specified).
    if (opts.computeErrorMap)
    {
        result.errorMap.width  = W;
        result.errorMap.height = H;
        result.errorMap.pixels.resize(static_cast<size_t>(W) * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const float t = errorMap.get(x, y);
                float r, g, b;
                jetColor(t, r, g, b);
                const int i = (y * W + x) * 4;
                result.errorMap.pixels[i+0] = r;
                result.errorMap.pixels[i+1] = g;
                result.errorMap.pixels[i+2] = b;
                result.errorMap.pixels[i+3] = 1.0f;
            }
    }
    return result;
}