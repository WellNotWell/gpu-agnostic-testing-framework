#include "image.h"

// stb_image and stb_image_write are header-only; define their implementations
// exactly once here.
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

// stbi_loadf is part of stb_image and is available via STB_IMAGE_IMPLEMENTATION.
// stbi_write_hdr is part of stb_image_write and is available via STB_IMAGE_WRITE_IMPLEMENTATION.

// tinyexr — single-header OpenEXR loader/writer.
// TINYEXR_IMPLEMENTATION must be defined in exactly one translation unit.
// TINYEXR_USE_MINIZ 1 (default): uses the bundled miniz; no system zlib needed.
#define TINYEXR_IMPLEMENTATION
#include "tinyexr.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>

// ---- loadImage --------------------------------------------------------------

Image loadImage(const std::string& path)
{
    int w = 0, h = 0, channels = 0;

    // Force 4-channel (RGBA) output for uniform downstream processing.
    unsigned char* raw = stbi_load(path.c_str(), &w, &h, &channels, 4);
    if (!raw)
        throw std::runtime_error("Failed to load image: " + path +
                                 " (" + stbi_failure_reason() + ")");

    Image img;
    img.width  = w;
    img.height = h;
    img.pixels.resize(static_cast<size_t>(w) * h * 4);

    // Convert uint8 [0,255] → float [0,1]
    const float inv = 1.0f / 255.0f;
    for (size_t i = 0; i < img.pixels.size(); ++i)
        img.pixels[i] = raw[i] * inv;

    stbi_image_free(raw);
    return img;
}

// ---- loadImageEXR -----------------------------------------------------------

Image loadImageEXR(const std::string& path)
{
    float* raw  = nullptr;
    int    w    = 0;
    int    h    = 0;
    const char* err = nullptr;

    // LoadEXR returns 0 (TINYEXR_SUCCESS) on success.
    // out is RGBA float32, allocated with malloc — must be freed with free().
    // In v0.9.5, err points to a static string literal (do not free it).
    int ret = LoadEXR(&raw, &w, &h, path.c_str(), &err);
    if (ret != TINYEXR_SUCCESS)
    {
        std::string msg = "Failed to load EXR image: " + path;
        if (err) { msg += " ("; msg += err; msg += ")"; }
        throw std::runtime_error(msg);
    }

    Image img;
    img.width  = w;
    img.height = h;
    img.pixels.resize(static_cast<size_t>(w) * h * 4);

    // Copy raw RGBA floats — values may exceed 1.0 for HDR content.
    std::copy(raw, raw + img.pixels.size(), img.pixels.begin());
    free(raw);
    return img;
}

// ---- saveImageEXR -----------------------------------------------------------
// Uses the tinyexr v0.9.5 low-level EXRImage / EXRHeader API.
// EXR stores channels in separate (non-interleaved) planes, typically BGR order.
void saveImageEXR(const std::string& path, const Image& img)
{
    if (img.empty())
        throw std::runtime_error("Cannot save empty image.");

    const int W = img.width;
    const int H = img.height;
    const size_t nPix = static_cast<size_t>(W) * H;

    // Split interleaved RGBA into per-channel planes (R, G, B).
    std::vector<float> chanR(nPix), chanG(nPix), chanB(nPix);
    for (size_t i = 0; i < nPix; ++i)
    {
        chanR[i] = img.pixels[i * 4 + 0];
        chanG[i] = img.pixels[i * 4 + 1];
        chanB[i] = img.pixels[i * 4 + 2];
    }

    // EXR channel order is alphabetical (B, G, R) — pointers must match.
    float* imagePtrs[3] = { chanB.data(), chanG.data(), chanR.data() };

    EXRImage exrImg;
    InitEXRImage(&exrImg);
    exrImg.num_channels = 3;
    exrImg.images       = reinterpret_cast<unsigned char**>(imagePtrs);
    exrImg.width        = W;
    exrImg.height       = H;

    EXRHeader exrHeader;
    InitEXRHeader(&exrHeader);
    exrHeader.num_channels = 3;
    exrHeader.channels = static_cast<EXRChannelInfo*>(
        malloc(sizeof(EXRChannelInfo) * 3));
    exrHeader.pixel_types = static_cast<int*>(malloc(sizeof(int) * 3));
    exrHeader.requested_pixel_types = static_cast<int*>(malloc(sizeof(int) * 3));

    // Channel names must match alphabetical EXR order: B, G, R
    const char* names[3] = { "B", "G", "R" };
    for (int c = 0; c < 3; ++c)
    {
        memset(exrHeader.channels[c].name, 0, 256);
        strncpy(exrHeader.channels[c].name, names[c], 255);
        exrHeader.pixel_types[c]           = TINYEXR_PIXELTYPE_FLOAT;
        exrHeader.requested_pixel_types[c] = TINYEXR_PIXELTYPE_FLOAT;
    }

    const char* err = nullptr;
    int ret = SaveEXRImageToFile(&exrImg, &exrHeader, path.c_str(), &err);

    free(exrHeader.channels);
    free(exrHeader.pixel_types);
    free(exrHeader.requested_pixel_types);

    if (ret != TINYEXR_SUCCESS)
    {
        std::string msg = "Failed to write EXR image: " + path;
        if (err) { msg += " ("; msg += err; msg += ")"; }
        throw std::runtime_error(msg);
    }
}

// ---- loadImageAuto ----------------------------------------------------------

Image loadImageAuto(const std::string& path)
{
    // Extract lowercase extension.
    std::string ext;
    const auto dot = path.rfind('.');
    if (dot != std::string::npos)
    {
        ext = path.substr(dot + 1);
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }

    if (ext == "exr")
        return loadImageEXR(path);
    if (ext == "hdr")
        return loadImageHDR(path);
    return loadImage(path);
}

// ---- loadImageHDR -----------------------------------------------------------

Image loadImageHDR(const std::string& path)
{
    int w = 0, h = 0, channels = 0;

    // stbi_loadf decodes Radiance HDR (RGBE) → linear float RGB.
    // Force 4-channel (RGBA) output for uniform downstream processing.
    float* raw = stbi_loadf(path.c_str(), &w, &h, &channels, 4);
    if (!raw)
        throw std::runtime_error("Failed to load HDR image: " + path +
                                 " (" + stbi_failure_reason() + ")");

    Image img;
    img.width  = w;
    img.height = h;
    img.pixels.resize(static_cast<size_t>(w) * h * 4);

    // Copy raw floats directly — values can exceed 1.0 for HDR content.
    std::copy(raw, raw + img.pixels.size(), img.pixels.begin());

    stbi_image_free(raw);
    return img;
}

// ---- saveImageHDR -----------------------------------------------------------

void saveImageHDR(const std::string& path, const Image& img)
{
    if (img.empty())
        throw std::runtime_error("Cannot save empty image.");

    // Radiance HDR format uses RGB only (no alpha).
    const size_t n = static_cast<size_t>(img.width) * img.height;
    std::vector<float> rgb(n * 3);
    for (size_t i = 0; i < n; ++i)
    {
        rgb[i * 3 + 0] = img.pixels[i * 4 + 0];
        rgb[i * 3 + 1] = img.pixels[i * 4 + 1];
        rgb[i * 3 + 2] = img.pixels[i * 4 + 2];
    }

    if (!stbi_write_hdr(path.c_str(), img.width, img.height, 3, rgb.data()))
        throw std::runtime_error("Failed to write HDR image: " + path);
}

// ---- saveImage --------------------------------------------------------------

void saveImage(const std::string& path, const Image& img)
{
    if (img.empty())
        throw std::runtime_error("Cannot save empty image.");

    const size_t n = static_cast<size_t>(img.width) * img.height * 4;
    std::vector<uint8_t> buf(n);

    for (size_t i = 0; i < n; ++i)
    {
        float v = img.pixels[i];
        // Clamp to [0,1] before converting
        v = std::max(0.0f, std::min(1.0f, v));
        buf[i] = static_cast<uint8_t>(v * 255.0f + 0.5f);
    }

    // stride = width * 4 bytes
    const int stride = img.width * 4;
    if (!stbi_write_png(path.c_str(), img.width, img.height, 4, buf.data(), stride))
        throw std::runtime_error("Failed to write image: " + path);
}
