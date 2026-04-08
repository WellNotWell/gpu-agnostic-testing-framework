# Development of a 3D Visualization Testing Framework Using GPU-Agnostic Image Comparison

This project implements a testing framework for 3D rendering pipelines that evaluates visual
correctness independently of the underlying GPU hardware.
The framework renders identical scenes on multiple adapters using Direct3D 12 and compares
the outputs with [FLIP](https://github.com/NVlabs/flip) — a perceptual image difference
metric developed by NVIDIA Research.

The core research question is whether a perceptual metric can serve as a hardware-agnostic
acceptance criterion: declaring two renders equivalent when they are indistinguishable to a
human observer, even if the raw pixel values differ due to vendor-specific floating-point
behaviour.
The framework includes six purpose-built Direct3D 12 scenes that cover the rasterizer
baseline, compute-heavy BRDF evaluation, Monte Carlo path tracing, and an HDR stress case
that deliberately exposes a known FLIP limitation — along with a fix via ACES tone-mapping
pre-processing.

Improvements over the original FLIP metric are implemented in `flip_tool_2`:

- **ACES tone-mapping pre-processing** (`--tonemap`) — converts HDR linear values into
  the SDR [0, 1] range before comparison, so that perceptually-identical HDR frames that
  differ only in raw luminance scale are correctly reported as MATCH.
- **Weber–Fechner perceptual masking** — automatically suppresses FLIP errors in
  high-frequency and edge-heavy regions where the human visual system is less sensitive,
  using local Weber contrast derived from a Sobel gradient. No manual tuning required.

---

## Requirements

- Windows 10/11
- Visual Studio 2022 (MSVC, with Desktop C++ workload)
- CMake 3.16+
- Windows SDK 10.0.22621+
- DirectX 12-capable GPU(s)

---

## Project Structure

```
thesis/
├── renderers/                  # Six Direct3D 12 scenes
│   ├── shared/                 # D3D12AppBase, D3D12Helpers (shared by all renderers)
│   ├── HelloTriangle/          # Rasterizer baseline          → PNG
│   ├── GrazingSpec/            # Cook-Torrance BRDF (compute) → PNG
│   ├── PathTracer/             # Cornell Box path tracer      → PNG
│   ├── Supernova/              # HDR stress scene             → EXR
│   ├── GrassField/             # High-frequency spatial noise → PNG
│   └── ToxicShadows/           # Hardware FP-divergence probe → PNG / EXR
├── flip_image/                 # Shared image I/O (PNG / EXR / HDR)
├── flip_tool/                  # FLIP v1 CLI  (wraps NVlabs/flip)
├── flip_tool_2/                # FLIP v2 CLI  (custom CPU reimplementation)
├── third_party/
│   └── tinyexr/                # Single-header OpenEXR library
├── scripts/
│   └── render_all.ps1          # Render all scenes on N GPUs + run FLIP
├── results/                    # Output images and FLIP diff maps (git-ignored)
└── CMakeLists.txt
```

---

## Build

### CLion

1. Clone the repository and open the root folder as a CMake project.
2. Select the **Release** configuration.
3. **Build → Build All** (`Ctrl+F9`).

Binaries are placed in `cmake-build-release/bin/`.

### Command line

Run from a plain `cmd.exe` (not PowerShell) so vcvars initialises correctly.
Locate `vcvars64.bat` for your Visual Studio installation and edition, then:

```bat
"C:\Program Files\Microsoft Visual Studio\<version>\<edition>\VC\Auxiliary\Build\vcvars64.bat"
cmake --build cmake-build-release --config Release
```

Common paths:

- VS 2022 Community — `...\2022\Community\...`
- VS 2022 Professional — `...\2022\Professional\...`
- VS 2019 Community — `...\2019\Community\...`

---

## Usage

### Automated: `render_all.ps1`

Renders all six scenes on every GPU, then runs FLIP on each pair.
Must be run from the project root.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1
```

**Parameters:**

| Flag                | Default                   | Description                                   |
|---------------------|---------------------------|-----------------------------------------------|
| `-BinDir <path>`    | `cmake-build-release\bin` | Directory containing the built executables    |
| `-AdapterCount <N>` | `2`                       | Number of GPUs to render on (indices 0 … N-1) |
| `-Width <px>`       | `1920`                    | Render width                                  |
| `-Height <px>`      | `1080`                    | Render height                                 |
| `-FlipVersion <1\   | 2>`                       | `2`                                           | Which FLIP tool to use for comparisons |

**Examples:**

```powershell
# FLIP v1 instead of v2
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1 -FlipVersion 1

# 4K resolution
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1 -Width 2560 -Height 1440

# Single GPU, no FLIP comparison
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1 -AdapterCount 1

# Custom binary directory
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1 -BinDir cmake-build-debug\bin
```

Outputs are saved to `results/`:

- `{scene}_gpu{N}.png` / `.exr` — rendered frames
- `{scene}_diff_0v{N}.png` — FLIP error heatmaps

### Manual: individual executables

Each renderer shares the same flags:

```
--adapter N          GPU index (default: 0)
--output  <path>     Output file path
--width   <px>       Render width  (default: screen width)
--height  <px>       Render height (default: screen height)
--list-adapters      List available GPUs and exit
--help
```

```bat
HelloTriangle.exe --adapter 0 --output results\ht_gpu0.png
GrazingSpec.exe   --adapter 1 --output results\gs_gpu1.png
PathTracer.exe    --adapter 0 --output results\pt_gpu0.png --width 1920 --height 1080
Supernova.exe     --adapter 0 --output results\sn_gpu0.exr
GrassField.exe    --adapter 0 --output results\gf_gpu0.png
ToxicShadows.exe  --adapter 0 --output results\ts_gpu0.png
```

### CLion Run Configuration

To run `render_all.ps1` directly from CLion:

| Field                 | Value                                                                                    |
|-----------------------|------------------------------------------------------------------------------------------|
| **Executable**        | `powershell.exe`                                                                         |
| **Program arguments** | `-ExecutionPolicy Bypass -File "$ProjectFileDir$\scripts\render_all.ps1" -FlipVersion 2` |
| **Working directory** | `$ProjectFileDir$`                                                                       |

> **Working directory must be set to `$ProjectFileDir$`** (project root).
> Without it, relative paths such as `results/` will not resolve correctly.

To run a single renderer:

| Field                 | Value                                                                |
|-----------------------|----------------------------------------------------------------------|
| **Executable**        | `cmake-build-release\bin\Supernova.exe`                              |
| **Program arguments** | `--adapter 0 --output "$ProjectFileDir$\results\supernova_gpu0.exr"` |
| **Working directory** | `$ProjectFileDir$`                                                   |

---

## FLIP Tools

Both tools compare two images and print a similarity score.
Exit code: `0` = MATCH, `1` = DIFFERENT.

### flip_tool (v1)

Thin wrapper around the [NVlabs/flip](https://github.com/NVlabs/flip) reference library.

```
flip_tool.exe --test <path> --reference <path> [options]

  --threshold <0–1>        Similarity threshold for MATCH (default: 0.95)
  --output-diff <path>     Save FLIP error heatmap PNG
  --print-raw              Print mean error value in [0,1]
  --hdr                    Force HDR evaluation
  --ldr                    Force LDR evaluation
  --ppd <float>            Pixels-per-degree override
  --monitor-distance <m>   Viewer distance in metres (default: 0.7)
  --monitor-width    <m>   Display width in metres (default: 0.7)
  --monitor-res-w  <px>    Display horizontal resolution (default: 3840)
  --help
```

### flip_tool_2 (v2)

Custom CPU-only reimplementation. Identical interface, plus advanced decision criteria and tone-mapping flags:

```
flip_tool_2.exe --test <path> --reference <path> [options]

  --threshold <0–1>        Similarity threshold for MATCH (default: 0.95)
  --output-diff <path>     Save FLIP error heatmap PNG
  --print-raw              Print mean error value in [0,1]
  --hdr                    Force HDR evaluation
  --ldr                    Force LDR evaluation
  --ppd <float>            Pixels-per-degree override
  --monitor-distance <m>   Viewer distance in metres (default: 0.7)
  --monitor-width    <m>   Display width in metres (default: 0.7)
  --monitor-res-w  <px>    Display horizontal resolution (default: 3840)
  --tonemap                Apply ACES filmic tone-mapping before FLIP
  --decision-mode <mode>   Logic for MATCH: AND (default), OR, SIMILARITY, ANOMALY
  --max-anomalies <%>      Max allowed statistical anomalies in % (default: 3.0)
  --help
```

#### `--tonemap` and the HDR Clipping problem

FLIP in HDR mode compares absolute luminance values. The **Supernova** scene deliberately
generates floor radiance of `[200, 10 000]` nit via a vendor-specific FP hash.
Both values clip to white on any SDR display (visually identical), but FLIP
sees a 50× luminance difference and reports DIFFERENT.

The `--tonemap` flag applies ACES filmic tone-mapping (Narkowicz 2015) to both images
before running FLIP, mapping HDR values into `[0, 1]` as they would appear on an SDR screen.

```bat
flip_tool_2.exe --reference results\supernova_gpu0.exr --test results\supernova_gpu1.exr
# Result: DIFFERENT (~19% mean error)

flip_tool_2.exe --reference results\supernova_gpu0.exr --test results\supernova_gpu1.exr --tonemap
# Result: MATCH
```

`--tonemap` is silently disabled on LDR images (all pixels ≤ 1.0).

---

## Improvements in flip_tool_2 over flip_tool (v1)

### 1. Perceptual masking via Weber–Fechner contrast

Standard FLIP weighs every pixel equally, which causes false DIFFERENT verdicts in
scenes with stochastic noise or high-frequency detail — regions where the human visual
system is inherently less sensitive to small errors.

`flip_tool_2` adds a **Weber–Fechner contrast masking** post-process applied directly
to the raw FLIP error map before the mean is computed:

1. **Luminance pre-pass** — the reference image is converted to greyscale once and stored
   in a flat `float` cache, avoiding redundant conversions.
2. **Sobel gradient** — a 3×3 Sobel operator computes the local edge magnitude `sobelMag`
   at each pixel.
3. **Weber contrast** — the gradient is normalised by local luminance:

   ```math
   W_contrast(x,y) = sobelMag(x,y) / (L(x,y) + 0.05)
   ```

   The epsilon `0.05` prevents division by zero in black regions and avoids
   over-amplifying noise in deep shadows (where the eye is also insensitive).
4. **Weight modulation** — the FLIP error at each pixel is suppressed proportionally:

   ```math
   Error'(x,y) = Error(x,y) * (1 - min(W_contrast, 0.85))
   ```

The masking is fully **automatic and scene-adaptive**: bright outdoor scenes with strong
edges produce naturally higher Weber contrast values and receive more suppression; dark
indoor scenes with subtle gradients are treated more strictly. No manual parameter tuning
is required.

### 2. ACES HDR tone-mapping (`--tonemap`)

Described in the section above. Converts HDR linear values to SDR [0, 1] before FLIP,
resolving the HDR clipping false-positive that exists in v1.

### 3. Statistical Anomaly Detection (3-Sigma Rule)

Traditional automated testing relies on a hardcoded similarity threshold (e.g., `95%`). This approach is brittle for
stochastic workloads like Monte Carlo path tracing, where inherent variance (noise) lowers the global similarity score,
causing false `DIFFERENT` verdicts even when the render is technically correct.

`flip_tool_2` introduces a zero-configuration statistical outlier detection pass. Instead of evaluating the absolute
error, it analyzes the distribution of the error map:

1. It calculates the mean error (```mu```) and standard deviation (```sigma```) across the entire FLIP error map in a
   single cache-friendly pass.
2. It computes a dynamic anomaly threshold using the empirical 3-sigma rule:```Threshold = max(0.05, mu + 3sigma)```
3. Any pixel with an error exceeding this dynamic threshold is flagged as a statistical anomaly (a true rendering
   artifact, rather than expected noise).

This allows the metric to automatically "understand" the noise level of a scene. Smooth scenes receive a strict
threshold, while noisy scenes receive a relaxed threshold, successfully isolating actual hardware-level rendering
deviations.

### 4. Multi-Criteria Decision Pipeline

To integrate seamlessly into automated CI/CD pipelines, `flip_tool_2` replaces rigid pass/fail logic with a flexible
decision matrix. Users can define exactly what constitutes a `MATCH` using the `--decision-mode` flag:

* **`AND` (Default):** The test must pass BOTH the global similarity threshold AND the strict anomaly limit.
  The strictest combined mode — recommended for deterministic rasterization scenes and CI regression gates.
* **`OR`:** The test passes if the image is globally similar (`--threshold`) OR if the number of severe
  artifacts is within the statistical margin of error (`--max-anomalies`). Ideal for hybrid automated test suites.
* **`SIMILARITY`:** Legacy mode. Evaluates only the classic FLIP similarity percentage.
* **`ANOMALY`:** Smart mode. Ignores global similarity and fails only if the percentage of statistical outliers exceeds
  the defined limit.

---

## GPU comparison results (NVIDIA RTX 3050 Ti vs Intel UHD)

Results measured at 1920 × 1080

| Scene          | flip_tool v1 | flip_tool_2 v2 | Delta    |
|----------------|:------------:|:--------------:|:--------:|
| HelloTriangle  |   100.0 %    |    100.0 %     |  +0.0 %  |
| GrazingSpec    |    89.9 %    |     93.3 %     |  +3.4 %  |
| PathTracer     |    77.8 %    |     81.2 %     |  +3.4 %  |
| GrassField     |    78.1 %    |     89.6 %     | +11.5 %  |
| Supernova      |    80.9 %    |    100.0 %     | +19.1 %  |
| ToxicShadows   |    96.5 %    |     88.2 %     |  −8.3 %  |

---

### 5. CIEDE2000 Color Difference (ΔE00)

`flip_tool_2` replaces the original HyAB + Hunt color difference with the industry-standard **CIEDE2000 (ΔE00)** formula
(CIE 142-2001), implemented in pure C++17. ΔE00 correctly accounts for perceptual non-uniformity across the Lightness,
Chroma, and Hue axes, including the blue–purple hue-rotation effect that HyAB ignores. This matters in practice:
the ToxicShadows scene exposes floating-point divergence between GPU vendors — on NVIDIA the shadow is a physically
correct soft gray, on Intel it becomes a vivid green gradient caused by vendor-specific FP32 rounding in `sin()`.
HyAB reported 96.5 % similarity and called it MATCH; CIEDE2000 correctly measured the chromatic shift and
returned 88.2 % so the AND default mode flags it as DIFFERENT, catching the hardware bug that v1 silently passed.

| Metric | flip_tool v1 (HyAB) | flip_tool_2 (CIEDE2000) |
|--------|---------------------|--------------------------|
| Similarity | 96.5 % | 88.2 % |
| Mean error | 0.0352 | 0.1179 |
| Result | **MATCH** ❌ | **DIFFERENT** ✓ |
