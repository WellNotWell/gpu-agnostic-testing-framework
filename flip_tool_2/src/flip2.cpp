#include "flip2_api.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

#define _USE_MATH_DEFINES
#include "FLIP_2.h"
#include <math.h>

static float monitorToPPD(float distance, float physWidth, int resWidth) {
    return FLIP::calculatePPD(distance, static_cast<float>(resWidth), physWidth);
}

static float acesTonemap(float x) {
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return std::max(0.0f, std::min(1.0f, (x * (a * x + b)) / (x * (c * x + d) + e)));
}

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

    FLIP::image<FLIP::color3> refImg(W, H);
    FLIP::image<FLIP::color3> tstImg(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            refImg.set(x, y, FLIP::color3(reference.at(x, y, 0), reference.at(x, y, 1), reference.at(x, y, 2)));
            tstImg.set(x, y, FLIP::color3(test.at(x, y, 0), test.at(x, y, 1), test.at(x, y, 2)));
        }

    const bool tonemapped = opts.tonemap;
    if (tonemapped) {
        applyTonemap(refImg, W, H);
        applyTonemap(tstImg, W, H);
    }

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

    if (!useHDR && !tonemapped) {
        refImg.sRGBToLinearRGB();
        tstImg.sRGBToLinearRGB();
    }

    FLIP::Parameters params;
    params.PPD =
            (opts.ppd > 0.0f) ? opts.ppd : monitorToPPD(opts.monitorDistance, opts.monitorWidth, opts.monitorResWidth);

    FLIP::image<float> errorMap(W, H, 0.0f);
    FLIP::evaluate(refImg, tstImg, useHDR, params, errorMap);

    double sum = 0.0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) sum += errorMap.get(x, y);

    FlipResult result;
    result.meanError = static_cast<float>(sum / static_cast<double>(W * H));
    result.similarityPercent = (1.0f - result.meanError) * 100.0f;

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
