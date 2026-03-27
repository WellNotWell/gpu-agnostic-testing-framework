# 3D Visualization Testing Framework Using GPU-Agnostic Image Comparison

A diploma project implementing the **FLIP perceptual image-difference metric**
(Andersson et al., NVIDIA, 2020) as a standalone CLI tool, designed to validate
rendered output from GPU-agnostic 3D renderers and demonstrate metric weaknesses
through purpose-built stress scenes.

---

## Repository Structure

```
thesis/
+-- CMakeLists.txt               <- root build (all renderers + flip_tool)
+-- README.md
+-- third_party/
|   +-- tinyexr/
|       +-- tinyexr.h            <- OpenEXR loader/writer (v0.9.5, header-only)
|
+-- flip_tool/                   <- main authored tool
|   +-- CMakeLists.txt
|   +-- src/
|       +-- main.cpp             <- CLI entry point
|       +-- image.h / image.cpp  <- PNG / EXR / HDR I/O
|       +-- flip_api.h           <- public API
|       +-- flip.cpp             <- FLIP metric (wraps NVlabs FLIP.h)
|
+-- renderers/
    +-- HelloTriangle/           <- D3D12 hello-world triangle
    +-- PathTracer/              <- Cornell Box Monte-Carlo path tracer
    +-- SmoothTracer/            <- Whitted-style ray tracer
    +-- GrazingSpec/             <- Cook-Torrance BRDF at grazing angles (Weakness #1)
    +-- Supernova/               <- HDR Clipping Exploit (Weakness #3)
```

---

## flip_tool -- FLIP Metric CLI

### Algorithm Overview

Implements the **FLIP** perceptual difference metric:

> *"FLIP: A Difference Evaluator for Alternating Images"*
> Andersson, Nilsson, Akenine-Moller et al., HPG / ACM ToG 2020
> https://github.com/NVlabs/flip

**LDR pipeline (PNG/BMP/TGA):**

1. Convert sRGB -> linear -> YCxCz opponent colour space
2. Spatial-frequency bandpass filtering at display PPD
3. Colour-difference map (blurred YCxCz Euclidean distance)
4. Feature-difference map (Sobel + Laplacian)
5. `error = colorDiff^0.4 + featureDiff^0.1` -> mean -> similarity %

**HDR pipeline (EXR/HDR -- auto-detected):**

Same as LDR but wraps the evaluation in an **exposure sweep** -- multiple
tone-mapped exposures are tested and the worst-case per-pixel error is kept.
Triggered automatically when any pixel value exceeds 1.0.

---

## Building

### Prerequisites

| Tool | Version |
|------|---------|
| CMake | > = 3.16 |
| MSVC | 2019+ |
| Internet (first build) | FetchContent downloads stb + NVlabs FLIP |

### Configure and build

```powershell
cd "d:\C++ projects\thesis"

# Configure
cmake -S . -B build

# Build all (renderers + flip_tool)
cmake --build build --config Release

# Binaries:
#   build\bin\Release\flip_tool.exe
#   build\bin\Release\HelloTriangle.exe
#   build\bin\Release\PathTracer.exe
#   build\bin\Release\SmoothTracer.exe
#   build\bin\Release\GrazingSpec.exe
#   build\bin\Release\Supernova.exe
```

---

## flip_tool -- Usage

```
flip_tool --test <path> --reference <path> [options]

Required:
  --test      <path>    Path to test image (PNG, BMP, TGA, EXR, or HDR)
  --reference <path>    Path to reference image (PNG, BMP, TGA, EXR, or HDR)

Options:
  --threshold <value>      Similarity threshold [0,1] for MATCH decision
                           (default: 0.95 = 95%)
  --output-diff <path>     Save FLIP error heatmap to this PNG file
  --print-raw              Also print mean FLIP error value in [0,1]
  --hdr                    Force HDR evaluation (exposure-sweep).
                           Default is AUTO: triggered when any pixel > 1.0.
  --ldr                    Force LDR evaluation. Overrides --hdr and auto.
                           Values above 1.0 are treated as saturated white.
  --ppd <value>            Pixels per degree (default: auto from monitor params)
                           Use 67.0 to match the official NVlabs FLIP tool.
  --monitor-distance <m>   Viewer distance in metres (default: 0.7)
  --monitor-width    <m>   Display physical width in metres (default: 0.7)
  --monitor-res-w  <px>    Display horizontal resolution (default: 3840)
  --help                   Show this help
```

### LDR / HDR mode selection

| Condition | Mode used |
|---|---|
| `--ldr` flag present | **LDR** (forced, highest priority) |
| `--hdr` flag present | **HDR** (forced) |
| Any pixel value > 1.0 | **HDR** (auto-detected) |
| All pixels in [0, 1] | **LDR** (auto-detected) |

`.exr` and `.hdr` files with HDR content automatically trigger HDR mode.

### Supported input formats

| Extension | Loader | Pixel values |
|---|---|---|
| `.png`, `.bmp`, `.tga` | stb_image (uint8) | [0, 1] sRGB |
| `.exr` | tinyexr v0.9.5 | linear float, any range |
| `.hdr` | stb_image (stbi_loadf) | linear float, any range |

### Exit codes

| Code | Meaning |
|------|---------|
| `0` | MATCH -- similarity >= threshold |
| `1` | DIFFERENT -- similarity < threshold |

### Examples

```powershell
# Basic LDR comparison (PNG)
flip_tool --test gpu0.png --reference gpu1.png

# With diff heatmap and raw error
flip_tool --test gpu0.png --reference gpu1.png `
          --threshold 0.90 --output-diff diff.png --print-raw

# HDR comparison -- auto-detected from .exr pixel values
flip_tool --test render_a.exr --reference render_b.exr --print-raw

# Force LDR on HDR images -- demonstrates HDR Clipping Exploit:
# images appear identical (all HDR values clip to white on SDR display)
flip_tool --test render_a.exr --reference render_b.exr --ldr --print-raw

# Match official NVlabs FLIP tool output exactly
flip_tool --test a.exr --reference b.exr --ppd 67
```

---

## Full Workflow: Cross-GPU Comparison

```powershell
$bin = ".\build\bin\Release"

# 1. List GPUs
& "$bin\HelloTriangle.exe" --list-adapters
# [0] NVIDIA GeForce RTX 3050 Ti Laptop GPU  (VRAM: 3962 MB)
# [1] Intel(R) UHD Graphics                  (VRAM: 128 MB)

# 2. Render on both GPUs
& "$bin\HelloTriangle.exe" --adapter 0 --output gpu0.png
& "$bin\HelloTriangle.exe" --adapter 1 --output gpu1.png

# 3. Compare
& "$bin\flip_tool.exe" --test gpu0.png --reference gpu1.png `
    --threshold 0.95 --output-diff diff.png --print-raw
# Similarity: 100.0%
# Mean FLIP error: 0.000238
# Result: MATCH
```

---

## Renderers

All renderers share the same CLI interface:

```
<renderer>.exe --adapter N --output path --width px --height px
<renderer>.exe --list-adapters
<renderer>.exe --help
```

Output format: **PNG** for LDR renderers, **EXR** for HDR renderers (Supernova).

---

### HelloTriangle

Microsoft D3D12 HelloTriangle extended with GPU selection and headless PNG capture.

```powershell
& "$bin\HelloTriangle.exe" --adapter 0 --output hello.png
```

**FLIP result:** 100.0% MATCH -- trivial scene, no floating-point divergence.

---

### PathTracer

Cornell Box Monte-Carlo path tracer. FP divergence source: recursive `sqrt()` +
`dot()` in ray-sphere intersection, compounded over multiple bounces.

```powershell
& "$bin\PathTracer.exe" --adapter 0 --output pt_nvidia.png
& "$bin\PathTracer.exe" --adapter 1 --output pt_intel.png
& "$bin\flip_tool.exe" --test pt_intel.png --reference pt_nvidia.png --print-raw
# Similarity: 77.3%   Mean FLIP error: 0.227   Result: DIFFERENT
```

---

### SmoothTracer

Whitted-style ray tracer with reflective spheres.

```powershell
& "$bin\SmoothTracer.exe" --adapter 0 --output sm_nvidia.png
& "$bin\SmoothTracer.exe" --adapter 1 --output sm_intel.png
& "$bin\flip_tool.exe" --test sm_intel.png --reference sm_nvidia.png --print-raw
# Similarity: 98.1%   Mean FLIP error: 0.019   Result: MATCH
```

---

### GrazingSpec -- Weakness #1: Specular BRDF at Grazing Angles

Cook-Torrance BRDF (GGX NDF + Smith G + Schlick Fresnel, **no denominator
clamping**) on a mirror-polished floor viewed at ~0.2 degrees elevation.

**FP divergence sources:**

- `rsqrt()` in `normalize(L+V)` when half-vector y-component ~= 0
- `sqrt(disc)` in sphere intersection repeated across lights and bounces

The floor uses a hash checkerboard in **cyan (0,1,1) / magenta (1,0,1)** colour,
maximizing FLIP opponent-channel error. Pattern cells are sized to exploit 1-ULP
differences in vendor `rsqrt()` implementations.

```powershell
& "$bin\GrazingSpec.exe" --adapter 0 --output gs_nvidia.png
& "$bin\GrazingSpec.exe" --adapter 1 --output gs_intel.png
& "$bin\flip_tool.exe" --test gs_intel.png --reference gs_nvidia.png --print-raw
# Similarity: 82.5%   Mean FLIP error: 0.175   Result: DIFFERENT
```

---

### Supernova -- Weakness #3: HDR Clipping Exploit

**Purpose:** demonstrate that LDR FLIP cannot detect a 50x absolute-brightness
difference that is completely invisible to a human on an SDR display.

**How it works:**

The floor emits luminance in **[200, 10 000] nit**, where the exact value per
pixel is determined by a vendor-specific FP hash of the ray direction vector:

```hlsl
float noise = frac(sin(dot(rd, float3(12.9898, 78.233, 45.164))
                   * 100000.0) * 43758.5453);
float extremeIntensity = lerp(200.0, 10000.0, noise);
```

`sin(x)` at `|x| ~= 100 000` requires range-reduction (`x mod 2*pi`). Intel and
NVIDIA use different algorithms (Payne-Hanek vs. Cody-Waite), producing
systematically different `noise` values for the same pixel on different GPUs.

**What a human sees:** both renders show a uniformly white floor -- any SDR
monitor clips everything above ~80 nit to white.

**What HDR FLIP sees:** 200.0 vs 10 000.0 -> 50x difference -> `DIFFERENT`.

Output format: **OpenEXR (`.exr`)** -- raw float32, no tone-mapping, no gamma,
no `saturate()`. D3D12 render target format: `DXGI_FORMAT_R32G32B32A32_FLOAT`.

```powershell
& "$bin\Supernova.exe" --adapter 0 --output sn_nvidia.exr
& "$bin\Supernova.exe" --adapter 1 --output sn_intel.exr

# HDR FLIP -- auto-detected because pixel values >> 1.0:
& "$bin\flip_tool.exe" --test sn_intel.exr --reference sn_nvidia.exr --print-raw
# Similarity: 80.8%   Mean FLIP error: 0.192   Result: DIFFERENT

# Force LDR -- shows what a human / SDR tool would conclude:
& "$bin\flip_tool.exe" --test sn_intel.exr --reference sn_nvidia.exr --ldr --print-raw
# Similarity: 100.0%   Mean FLIP error: 0.000005   Result: MATCH
```

The contrast between the two results is the core of the demonstration: HDR FLIP
detects a physically large difference that is completely imperceptible on standard
display hardware.

---

## FLIP Results Summary

| Renderer | Similarity | Mean Error | Verdict | Notes |
|---|---|---|---|---|
| HelloTriangle | 100.0% | 0.000238 | MATCH | trivial geometry |
| SmoothTracer | 98.1% | 0.019 | MATCH | below 95% threshold |
| GrazingSpec | 82.5% | 0.175 | **DIFFERENT** | grazing-angle BRDF stress |
| Supernova (HDR) | 80.8% | 0.192 | **DIFFERENT** | HDR clipping exploit |
| PathTracer | 77.3% | 0.227 | **DIFFERENT** | Monte-Carlo path tracing |
| Supernova (`--ldr`) | 100.0% | 0.000005 | MATCH | same images, forced LDR |

---

## Dependencies

| Library | How obtained |
|---------|-------------|
| [NVlabs FLIP](https://github.com/NVlabs/flip) (`FLIP.h`) | CMake FetchContent |
| [stb_image / stb_image_write](https://github.com/nothings/stb) | CMake FetchContent |
| [tinyexr v0.9.5](https://github.com/syoyo/tinyexr) | `third_party/tinyexr/tinyexr.h` |

No CUDA. No GPU libraries. CPU-only FLIP implementation.

---

## References

- Andersson, P., Nilsson, J., Akenine-Moller, T., Oskarsson, M., Astrom, K., & Fairchild, M. D. (2020).
  **FLIP: A Difference Evaluator for Alternating Images.**
  *High Performance Graphics (HPG)*, ACM/EUROGRAPHICS.
  https://github.com/NVlabs/flip

- stb single-file public domain libraries: https://github.com/nothings/stb

- Syoyo Fujita. tinyexr -- Tiny OpenEXR image loader/saver library.
  https://github.com/syoyo/tinyexr
