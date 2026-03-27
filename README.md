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
The framework includes four purpose-built Direct3D 12 scenes that cover the rasterizer
baseline, compute-heavy BRDF evaluation, Monte Carlo path tracing, and an HDR stress case
that deliberately exposes a known FLIP limitation — along with a fix via ACES tone-mapping
pre-processing.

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
├── renderers/                  # Four Direct3D 12 scenes
│   ├── shared/                 # D3D12AppBase, D3D12Helpers (shared by all renderers)
│   ├── HelloTriangle/          # Rasterizer baseline         → PNG
│   ├── GrazingSpec/            # Cook-Torrance BRDF (compute) → PNG
│   ├── PathTracer/             # Cornell Box path tracer      → PNG
│   └── Supernova/              # HDR stress scene             → EXR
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

Renders all four scenes on every GPU, then runs FLIP on each pair.
Must be run from the project root.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\render_all.ps1
```

**Parameters:**

| Flag | Default | Description |
|---|---|---|
| `-BinDir <path>` | `cmake-build-release\bin` | Directory containing the built executables |
| `-AdapterCount <N>` | `2` | Number of GPUs to render on (indices 0 … N-1) |
| `-Width <px>` | `1920` | Render width |
| `-Height <px>` | `1080` | Render height |
| `-FlipVersion <1\|2>` | `2` | Which FLIP tool to use for comparisons |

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
```

### CLion Run Configuration

To run `render_all.ps1` directly from CLion:

| Field | Value |
|---|---|
| **Executable** | `powershell.exe` |
| **Program arguments** | `-ExecutionPolicy Bypass -File "$ProjectFileDir$\scripts\render_all.ps1" -FlipVersion 2` |
| **Working directory** | `$ProjectFileDir$` |

> **Working directory must be set to `$ProjectFileDir$`** (project root).
> Without it, relative paths such as `results/` will not resolve correctly.

To run a single renderer:

| Field | Value |
|---|---|
| **Executable** | `cmake-build-release\bin\Supernova.exe` |
| **Program arguments** | `--adapter 0 --output "$ProjectFileDir$\results\supernova_gpu0.exr"` |
| **Working directory** | `$ProjectFileDir$` |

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

Custom CPU-only reimplementation. Identical interface, plus one extra flag:

```
flip_tool_2.exe --test <path> --reference <path> [options]

  (all flags from v1, plus:)
  --tonemap                Apply ACES filmic tone-mapping before FLIP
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
