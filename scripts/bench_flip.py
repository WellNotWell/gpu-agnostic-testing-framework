#!/usr/bin/env python3
"""
bench_flip.py — Performance benchmark for flip_tool and flip_tool_2.

Measures wall-clock time of FLIP comparison (final decision generation)
across six scenes, four resolutions, and (for v2) four decision modes.

Phase 1: Render two copies of each scene (reference + test) at each resolution
         using a single GPU.
Phase 2: Run the chosen flip tool for every (scene, resolution[, mode]) cell,
         repeat N_REPS times and record mean time.
Phase 3: Print a summary table and save results to bench_results_v{1|2}.csv.

Usage:
    python scripts/bench_flip.py                         # flip_tool_2, prompts for GPU
    python scripts/bench_flip.py --flip-version 1        # use flip_tool (v1, no decision modes)
    python scripts/bench_flip.py --gpu 0                 # use GPU 0
    python scripts/bench_flip.py --reps 5                # 5 repetitions per cell
    python scripts/bench_flip.py --config Release
    python scripts/bench_flip.py --skip-render           # reuse existing images
"""

import argparse
import csv
import os
import re
import subprocess
import sys
import textwrap
import time

if os.name == "nt":
    os.system("color")


class C:
    RESET = "\033[0m"
    BOLD = "\033[1m"
    DIM = "\033[2m"
    RED = "\033[91m"
    GREEN = "\033[92m"
    YELLOW = "\033[93m"
    BLUE = "\033[94m"
    CYAN = "\033[96m"


SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.dirname(SCRIPT_DIR)

CONFIGS = {
    "Release": "cmake-build-release",
    "Debug": "cmake-build-debug",
    "RelWithDebInfo": "cmake-build-relwithdebinfo",
}

SCENES = [
    {"name": "hellotriangle", "exe": "HelloTriangle.exe", "ext": "png"},
    {"name": "grazingspec", "exe": "GrazingSpec.exe", "ext": "png"},
    {"name": "pathtracer", "exe": "PathTracer.exe", "ext": "png"},
    {"name": "supernova", "exe": "Supernova.exe", "ext": "exr"},
    {"name": "grassfield", "exe": "GrassField.exe", "ext": "png"},
    {"name": "toxicshadows", "exe": "ToxicShadows.exe", "ext": "png"},
]

RESOLUTIONS = [
    (640, 360),
    (1280, 720),
    (1920, 1080),
    (2560, 1440),
]

DECISION_MODES = ["AND", "OR", "SIMILARITY", "ANOMALY"]

N_REPS_DEFAULT = 5

SEP = f"{C.DIM}{'─' * 72}{C.RESET}"
SEP2 = f"{C.BLUE}{C.BOLD}{'═' * 72}{C.RESET}"


def banner(text: str) -> None:
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}{C.CYAN}{text}{C.RESET}")
    print(f"{SEP2}")


def ok(text: str) -> None:
    print(f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  {text}")


def warn(text: str) -> None:
    print(f"  [{C.YELLOW}{C.BOLD}WARN{C.RESET}]  {text}")


def fail(text: str) -> None:
    print(f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {text}", file=sys.stderr)


def list_gpus(probe_exe: str) -> list:
    adapters = []
    try:
        result = subprocess.run(
            [probe_exe, "--list-adapters"],
            capture_output=True, text=True, timeout=10,
        )
        for line in (result.stdout + result.stderr).splitlines():
            m = re.match(r"\s*\[(\d+)\]\s+(.+?)\s*(?:\(VRAM.*)?$", line)
            if m:
                adapters.append({"index": int(m.group(1)), "name": m.group(2).strip()})
    except Exception as exc:
        warn(f"Could not query adapters: {exc}")
    return adapters


def pick_gpu(probe_exe: str) -> int:
    print(f"\n{SEP}")
    print(f"  {C.BOLD}Available GPU adapters:{C.RESET}")
    print(SEP)
    adapters = list_gpus(probe_exe)
    if adapters:
        for a in adapters:
            print(f"    [{C.CYAN}{C.BOLD}{a['index']}{C.RESET}]  {a['name']}")
    else:
        print(f"    {C.DIM}(could not retrieve adapter list){C.RESET}")
    print(SEP)
    while True:
        raw = input(f"\n  {C.YELLOW}Enter GPU index to use for rendering:{C.RESET} ").strip()
        if raw.isdigit():
            return int(raw)
        print(f"  {C.RED}Please enter a non-negative integer.{C.RESET}")


def render_image(exe: str, gpu: int, out_path: str, width: int, height: int) -> tuple:
    """Render one frame. Returns (success, elapsed_s)."""
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    cmd = [exe, "--adapter", str(gpu), "--output", out_path,
           "--width", str(width), "--height", str(height)]
    t0 = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r.returncode == 0, time.perf_counter() - t0


def run_flip(flip_exe: str, ref_path: str, test_path: str, mode: str, version: int) -> tuple:
    """
    Run flip_tool (v1) or flip_tool_2 (v2) and measure wall-clock time.
    For v1 the mode argument is ignored (tool has no --decision-mode).
    Returns (success, elapsed_s).
    """
    cmd = [flip_exe, "--reference", ref_path, "--test", test_path]
    if version == 2:
        cmd += ["--decision-mode", mode]
    t0 = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, text=True)
    elapsed = time.perf_counter() - t0
    return r.returncode == 0, elapsed


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Benchmark flip_tool / flip_tool_2 decision time across scenes, resolutions, and modes.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=textwrap.dedent("""\
            Examples:
              python scripts/bench_flip.py
              python scripts/bench_flip.py --flip-version 1
              python scripts/bench_flip.py --gpu 0 --reps 10
              python scripts/bench_flip.py --skip-render
        """),
    )
    parser.add_argument("--flip-version", type=int, default=2, choices=[1, 2],
                        help="FLIP tool version to benchmark: 1 = flip_tool, 2 = flip_tool_2 (default)")
    parser.add_argument("--gpu", type=int, default=None, help="GPU adapter index for rendering")
    parser.add_argument("--config", default="Release", choices=list(CONFIGS), help="Build configuration")
    parser.add_argument("--reps", type=int, default=N_REPS_DEFAULT, help="Repetitions per cell (default: 5)")
    parser.add_argument("--skip-render", action="store_true", help="Skip rendering phase, reuse existing images")
    parser.add_argument("--out-csv", default=None, help="Output CSV path (default: results/bench_results_v{1|2}.csv)")
    args = parser.parse_args()

    flip_version = args.flip_version
    exe_name = "flip_tool_2.exe" if flip_version == 2 else "flip_tool.exe"
    if args.out_csv is None:
        args.out_csv = os.path.join(PROJECT_ROOT, "results", f"bench_results_v{flip_version}.csv")

    build_dir = os.path.join(PROJECT_ROOT, CONFIGS[args.config], "bin")
    flip_exe = os.path.join(build_dir, exe_name)

    if not os.path.exists(flip_exe):
        fail(f"{exe_name} not found at: {flip_exe}")
        fail("Run 'python scripts/build.py' first.")
        return 1

    gpu_index = args.gpu
    if gpu_index is None and not args.skip_render:
        probe = os.path.join(build_dir, SCENES[0]["exe"])
        if os.path.exists(probe):
            gpu_index = pick_gpu(probe)
        else:
            warn("Could not find a renderer to probe adapters; defaulting to GPU 0.")
            gpu_index = 0

    bench_dir = os.path.join(PROJECT_ROOT, "results", "bench")

    banner("PHASE 1 / 2  —  Rendering reference and test frames")

    render_ok = True
    if not args.skip_render:
        total_renders = len(SCENES) * len(RESOLUTIONS)
        done = 0
        for scene in SCENES:
            exe_path = os.path.join(build_dir, scene["exe"])
            if not os.path.exists(exe_path):
                warn(f"Skipping {scene['name']} — exe not found: {exe_path}")
                continue
            for (w, h) in RESOLUTIONS:
                label = f"{scene['name']}  {w}x{h}"
                for role in ("ref", "test"):
                    out = os.path.join(bench_dir, f"{scene['name']}_{w}x{h}_{role}.{scene['ext']}")
                    if os.path.exists(out):
                        ok(f"{label} [{role}] already exists — skipping render")
                        continue
                    success, elapsed = render_image(exe_path, gpu_index, out, w, h)
                    done += 1
                    if success:
                        ok(f"{label} [{role}]  {elapsed:.2f}s")
                    else:
                        warn(f"{label} [{role}]  render FAILED")
                        render_ok = False

        if not render_ok:
            warn("Some renders failed — benchmark may be incomplete.")
    else:
        print(f"  {C.DIM}[skip-render] Using existing images in {bench_dir}{C.RESET}")

    tool_label = f"flip_tool_2 (v2)" if flip_version == 2 else "flip_tool (v1)"
    banner(f"PHASE 2 / 2  —  Timing {tool_label} decisions")

    rows = []  # (scene, W, H, mode, mean_ms, min_ms, max_ms)

    active_modes = DECISION_MODES if flip_version == 2 else ["DEFAULT"]

    for scene in SCENES:
        for (w, h) in RESOLUTIONS:
            ref_path = os.path.join(bench_dir, f"{scene['name']}_{w}x{h}_ref.{scene['ext']}")
            test_path = os.path.join(bench_dir, f"{scene['name']}_{w}x{h}_test.{scene['ext']}")
            if not os.path.exists(ref_path) or not os.path.exists(test_path):
                warn(f"Missing images for {scene['name']} {w}x{h} — skipping")
                continue

            for mode in active_modes:
                times_ms = []
                for rep in range(args.reps):
                    success, elapsed = run_flip(flip_exe, ref_path, test_path, mode, flip_version)
                    if success:
                        times_ms.append(elapsed * 1000.0)
                    else:
                        warn(f"{exe_name} failed: {scene['name']} {w}x{h} {mode} rep={rep}")

                if times_ms:
                    mean_ms = sum(times_ms) / len(times_ms)
                    min_ms = min(times_ms)
                    max_ms = max(times_ms)
                    rows.append((
                        scene["name"], w, h, mode,
                        round(mean_ms, 2), round(min_ms, 2), round(max_ms, 2)
                    ))
                    ok(f"{scene['name']:15s}  {w}x{h}  {mode:10s}  "
                       f"mean={mean_ms:7.1f} ms  min={min_ms:7.1f} ms  max={max_ms:7.1f} ms")

    banner("Results")

    os.makedirs(os.path.dirname(args.out_csv), exist_ok=True)
    with open(args.out_csv, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["scene", "width", "height", "mode", "mean_ms", "min_ms", "max_ms"])
        writer.writerows(rows)

    print(f"\n  Saved to: {C.BOLD}{args.out_csv}{C.RESET}\n")

    col_w = [15, 10, 10, 10, 12, 12, 12]
    header = ["Scene", "Width", "Height", "Mode", "Mean (ms)", "Min (ms)", "Max (ms)"]
    fmt_row = lambda vals: "  " + "  ".join(str(v).ljust(w) for v, w in zip(vals, col_w))

    print(f"  {C.BOLD}" + "  ".join(h.ljust(w) for h, w in zip(header, col_w)) + C.RESET)
    print(f"  {'─' * sum(col_w + [2 * len(col_w)])}")
    for (scene, W, H, mode, mean_ms, min_ms, max_ms) in rows:
        print(fmt_row([scene, W, H, mode, f"{mean_ms:.1f}", f"{min_ms:.1f}", f"{max_ms:.1f}"]))

    print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
