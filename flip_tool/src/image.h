#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <stdexcept>

// ----------------------------------------------------------------------------
// Image — simple floating-point RGBA image container.
// Pixels are stored in row-major order, each channel in [0, 1].
// ----------------------------------------------------------------------------
struct Image
{
    int width  = 0;
    int height = 0;

    // Interleaved RGBA, size == width * height * 4
    std::vector<float> pixels;

    // Access pixel channel at (x, y): channel c in {0=R,1=G,2=B,3=A}
    float& at(int x, int y, int c)
    {
        return pixels[(y * width + x) * 4 + c];
    }
    float at(int x, int y, int c) const
    {
        return pixels[(y * width + x) * 4 + c];
    }

    bool empty() const { return pixels.empty(); }
};

// Load a PNG (or any stb_image-supported format: png, bmp, tga) from disk.
// Returns an Image with float pixels in [0,1] (sRGB-encoded).
// Throws std::runtime_error on failure.
Image loadImage(const std::string& path);

// Load an OpenEXR (.exr) file from disk using tinyexr.
// Returns an Image with LINEAR float pixels; values may exceed 1.0 for HDR.
// Alpha channel is filled with 1.0 if not present in the file.
// Throws std::runtime_error on failure.
Image loadImageEXR(const std::string& path);

// Dispatch loadImage or loadImageEXR based on the file extension.
// ".exr" (case-insensitive) → loadImageEXR; everything else → loadImage.
Image loadImageAuto(const std::string& path);

// Save an Image as a PNG file.
// Expects pixel values in [0, 1] — they are clamped and converted to uint8.
// Throws std::runtime_error on failure.
void saveImage(const std::string& path, const Image& img);

// Save an Image as an OpenEXR (.exr) file using tinyexr.
// Stores linear float values; channel values above 1.0 are preserved.
// Throws std::runtime_error on failure.
void saveImageEXR(const std::string& path, const Image& img);

// Load a Radiance HDR (.hdr) image from disk using stbi_loadf.
// Returns an Image with float pixels in LINEAR space; values may exceed 1.0.
// Throws std::runtime_error on failure.
Image loadImageHDR(const std::string& path);

// Save an Image as a Radiance HDR (.hdr) file using stbi_write_hdr.
// Expects linear float pixel values (may exceed 1.0). Alpha channel is discarded.
// Throws std::runtime_error on failure.
void saveImageHDR(const std::string& path, const Image& img);
