#!/usr/bin/env python3
"""
test_all.py — Render all scenes on every available GPU and compare with FLIP.

Phase 1: Render
    For each adapter [0..N-1] renders every scene:
    results/<scene>_<GPU_Name>.<ext>

Phase 2: Compare
    For each scene compares GPU 0 (reference) against GPU 1, 2, … with FLIP.
    Diff images: results/<scene>_diff_<GPU0>_vs_<GPU1>.png

Usage:
    python scripts/test_all.py                         # auto-detect all adapters
    python scripts/test_all.py --adapters 0 1          # specific adapter indices
    python scripts/test_all.py --flip-version 1        # use original flip_tool
    python scripts/test_all.py --width 2560 --height 1440
    python scripts/test_all.py --config Debug
    python scripts/test_all.py --skip-render           # only run FLIP (reuse existing images)
"""

import argparse
import os
import re
import subprocess
import sys
import textwrap
import time

if os.name == 'nt':
    os.system('color')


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

SEP = f"{C.DIM}─{C.RESET}" * 72
SEP2 = f"{C.BLUE}{C.BOLD}═{C.RESET}" * 72

GREEN = "\033[92m"
YELLOW = "\033[93m"
RED = "\033[91m"
CYAN = "\033[96m"
RESET = "\033[0m"


def banner(text: str) -> None:
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}{C.CYAN}{text}{C.RESET}")
    print(f"{SEP2}")


def phase(n: int, total: int, text: str) -> None:
    print(f"\n  {C.BOLD}{C.CYAN}PHASE {n}/{total}{C.RESET}  {C.BOLD}{text}{C.RESET}")
    print(f"  {SEP}")


def warn(text: str) -> None:
    print(f"  [{C.YELLOW}{C.BOLD}WARN{C.RESET}]  {text}")


def fail(text: str) -> None:
    print(f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {text}")


def fmt_time(seconds: float) -> str:
    if seconds < 1:
        return f"{seconds * 1000:.0f}ms"
    if seconds < 60:
        return f"{seconds:.1f}s"
    return f"{seconds / 60:.1f}min"


def list_gpus(probe_exe: str) -> list[dict]:
    """
    Returns list of {index, name, raw} dicts by parsing --list-adapters output.
    Expected format:  [0] NVIDIA GeForce RTX 3060 Ti  (VRAM: 8192 MB)
    """
    adapters = []
    try:
        result = subprocess.run(
            [probe_exe, "--list-adapters"],
            capture_output=True, text=True, timeout=10,
        )
        for line in (result.stdout + result.stderr).splitlines():
            m = re.match(r"\s*\[(\d+)\]\s+(.+?)(?:\s+\(VRAM.*)?$", line)
            if m:
                adapters.append({
                    "index": int(m.group(1)),
                    "name": m.group(2).strip(),
                    "raw": line.strip(),
                })
    except Exception as exc:
        warn(f"Could not query adapters: {exc}")
    return adapters


def sanitize_name(name: str) -> str:
    name = re.sub(r"\(R\)|\(TM\)|\(C\)", "", name, flags=re.IGNORECASE)
    name = re.sub(r"[^A-Za-z0-9]+", "_", name)
    return name.strip("_")


def render_scene(exe: str, gpu_index: int, out_file: str,
                 width: int, height: int) -> tuple[bool, float]:
    os.makedirs(os.path.dirname(out_file) or ".", exist_ok=True)
    cmd = [exe, "--adapter", str(gpu_index),
           "--output", out_file,
           "--width", str(width),
           "--height", str(height)]
    t0 = time.perf_counter()
    r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return r.returncode == 0, time.perf_counter() - t0


def run_flip(flip_exe: str, ref: str, test: str, diff: str) -> tuple[bool, float, str, str]:
    """Returns (match, elapsed, mean_error_string, raw_output)."""
    cmd = [flip_exe, "--reference", ref, "--test", test,
           "--output-diff", diff, "--print-raw"]
    t0 = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, text=True)
    elapsed = time.perf_counter() - t0

    out = r.stdout + r.stderr
    match = re.search(
        r"(?:mean\s+flip\d*\s+error|mean\s+error|mean)\s*[=:]\s*([\d.eE+\-]+)",
        out, re.IGNORECASE
    )
    mean = f"{float(match.group(1)):.4f}" if match else "—"
    return r.returncode == 0, elapsed, mean, out.rstrip()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Render all scenes on every GPU and compare with FLIP.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=textwrap.dedent("""\
            Examples:
              python scripts/test_all.py
              python scripts/test_all.py --adapters 0 1
              python scripts/test_all.py --flip-version 1
              python scripts/test_all.py --width 2560 --height 1440
              python scripts/test_all.py --skip-render
        """),
    )
    parser.add_argument(
        "--adapters", nargs="+", type=int, default=None, metavar="N",
        help="Adapter indices to use (default: all detected adapters)",
    )
    parser.add_argument(
        "--config", choices=CONFIGS.keys(), default="Release",
        help="Build configuration (default: Release)",
    )
    parser.add_argument(
        "--width", type=int, default=1920, help="Render width  (default: 1920)")
    parser.add_argument(
        "--height", type=int, default=1080, help="Render height (default: 1080)")
    parser.add_argument(
        "--flip-version", type=int, choices=[1, 2], default=2, metavar="1|2",
        help="FLIP tool version: 1=flip_tool, 2=flip_tool_2 (default: 2)",
    )
    parser.add_argument(
        "--out-dir", default=None, metavar="DIR",
        help="Output directory (default: <project>/results)",
    )
    parser.add_argument(
        "--skip-render", action="store_true",
        help="Skip rendering phase — only run FLIP on existing images",
    )
    args = parser.parse_args()

    build_dir = os.path.join(PROJECT_ROOT, CONFIGS[args.config])
    bin_dir = os.path.join(build_dir, "bin")
    results_dir = args.out_dir or os.path.join(PROJECT_ROOT, "results")
    flip_exe = os.path.join(bin_dir,
                            "flip_tool.exe" if args.flip_version == 1
                            else "flip_tool_2.exe")
    flip_label = f"flip_tool (v{args.flip_version})"

    if not os.path.isdir(bin_dir):
        fail(f"Binary directory not found: {bin_dir}")
        print(f"          Run  {C.CYAN}python scripts/build.py --config {args.config}{C.RESET}  first.")
        return 1

    os.makedirs(results_dir, exist_ok=True)

    probe_exe = os.path.join(bin_dir, "GrazingSpec.exe")
    all_adapters = list_gpus(probe_exe)

    if not all_adapters:
        fail("No GPU adapters found. Is GrazingSpec.exe built?")
        return 1

    if args.adapters is not None:
        adapters = [a for a in all_adapters if a["index"] in args.adapters]
        missing = set(args.adapters) - {a["index"] for a in adapters}
        if missing:
            warn(f"Adapter(s) not found: {sorted(missing)}")
    else:
        adapters = all_adapters

    if len(adapters) < 1:
        fail("No usable adapters.")
        return 1

    for a in adapters:
        a["safe_name"] = sanitize_name(a["name"])

    banner(f"Thesis — Full GPU Test  [{args.config}]  {args.width}x{args.height}")
    print(f"\n  {C.DIM}{'Adapters':12}:{C.RESET} {len(adapters)}")
    for a in adapters:
        print(
            f"    [{C.CYAN}{C.BOLD}{a['index']}{C.RESET}] {a['name']}  {C.DIM}→{C.RESET}  {C.YELLOW}{a['safe_name']}{C.RESET}")
    print(f"  {C.DIM}{'Scenes':12}:{C.RESET} {len(SCENES)}")
    print(f"  {C.DIM}{'FLIP':12}:{C.RESET} {flip_label}")
    print(f"  {C.DIM}{'Output':12}:{C.RESET} {results_dir}")

    total_timer = time.perf_counter()

    render_results: list[dict] = []

    if not args.skip_render:
        phase(1, 2, f"Rendering {len(SCENES)} scene(s) on {len(adapters)} adapter(s)")

        col_w = 20
        print(f"\n  {'Scene':<{col_w}}  {'GPU':<36}  {'Status':<8}  {'Time':>6}  File")
        print(f"  {'─' * col_w}  {'─' * 36}  {'─' * 8}  {'─' * 6}  {'─' * 35}")

        for adapter in adapters:
            for scene in SCENES:
                exe = os.path.join(bin_dir, scene["exe"])
                out_file = os.path.join(results_dir,
                                        f"{scene['name']}_{adapter['safe_name']}.{scene['ext']}")

                gpu_label = f"[{adapter['index']}] {adapter['name']}"[:36]

                if not os.path.exists(exe):
                    print(f"  {scene['name']:<{col_w}}  {gpu_label:<36}  {'SKIP':<8}  {'—':>6}  (exe missing)")
                    render_results.append({"scene": scene["name"], "adapter": adapter,
                                           "status": "skip", "file": out_file})
                    continue

                print(f"  {scene['name']:<{col_w}}  {gpu_label:<36}  ", end="", flush=True)
                ok, elapsed = render_scene(exe, adapter["index"], out_file,
                                           args.width, args.height)
                leaf = os.path.basename(out_file)

                if ok:
                    print(
                        f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  {C.CYAN}{scene['name']:<{col_w}}{C.RESET} finished in {C.DIM}{fmt_time(elapsed):>6}{C.RESET} -> {C.DIM}{leaf}{C.RESET}\n")
                    render_results.append({"scene": scene["name"], "adapter": adapter,
                                           "status": "ok", "file": out_file})
                else:
                    print(
                        f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {C.RED}{scene['name']:<{col_w}}{C.RESET} failed in {C.DIM}{fmt_time(elapsed):>6}{C.RESET}\n")
                    render_results.append({"scene": scene["name"], "adapter": adapter,
                                           "status": "fail", "file": out_file})
    else:
        print(
            f"\n  [{C.YELLOW}{C.BOLD}INFO{C.RESET}]  --skip-render: using existing images in {C.DIM}{results_dir}{C.RESET}")
        for adapter in adapters:
            for scene in SCENES:
                out_file = os.path.join(results_dir,
                                        f"{scene['name']}_{adapter['safe_name']}.{scene['ext']}")
                render_results.append({"scene": scene["name"], "adapter": adapter,
                                       "status": "ok" if os.path.exists(out_file) else "skip",
                                       "file": out_file})

    # ====================================================================== #
    #  PHASE 2 — FLIP comparisons
    # ====================================================================== #
    flip_results: list[dict] = []

    if len(adapters) < 2:
        print(f"\n  [{C.YELLOW}{C.BOLD}INFO{C.RESET}]  Only one adapter — skipping FLIP comparisons.")
    elif not os.path.exists(flip_exe):
        warn(f"{flip_label} not found at {flip_exe} — skipping FLIP.")
    else:
        ref_adapter = adapters[0]
        test_adapters = adapters[1:]

        phase(2, 2, f"FLIP comparisons via {flip_label} (reference = [{ref_adapter['index']}] {ref_adapter['name']})")

        for scene in SCENES:
            ref_file = os.path.join(results_dir,
                                    f"{scene['name']}_{ref_adapter['safe_name']}.{scene['ext']}")

            if not os.path.exists(ref_file):
                print(f"\n  {C.YELLOW}{scene['name']}{C.RESET}  —  reference missing, skipping")
                continue

            for test_adapter in test_adapters:
                test_file = os.path.join(results_dir,
                                         f"{scene['name']}_{test_adapter['safe_name']}.{scene['ext']}")
                diff_file = os.path.join(results_dir,
                                         f"{scene['name']}_diff_"
                                         f"{ref_adapter['safe_name']}_vs_"
                                         f"{test_adapter['safe_name']}.png")

                pair_label = (f"[{ref_adapter['index']}] {ref_adapter['name']}  vs  "
                              f"[{test_adapter['index']}] {test_adapter['name']}")

                print(f"\n  {C.CYAN}{C.BOLD}{scene['name']}{C.RESET}  —  {pair_label}")
                print(f"  {SEP}")

                if not os.path.exists(test_file):
                    print(
                        f"  [{C.YELLOW}{C.BOLD}SKIP{C.RESET}]  test image missing: {C.DIM}{os.path.basename(test_file)}{C.RESET}")
                    flip_results.append({"scene": scene["name"],
                                         "ref": ref_adapter, "test": test_adapter,
                                         "verdict": "skip", "mean": "—"})
                    continue

                match, elapsed, mean, raw = run_flip(flip_exe, ref_file, test_file, diff_file)

                for line in raw.splitlines():
                    print(f"  {line}")
                print(f"  diff → {os.path.basename(diff_file)}  ({fmt_time(elapsed)})")

                v = "match" if match else "different"
                flip_results.append({"scene": scene["name"],
                                     "ref": ref_adapter, "test": test_adapter,
                                     "verdict": v, "mean": mean,
                                     "diff": os.path.basename(diff_file)})

    total_elapsed = time.perf_counter() - total_timer

    banner("SUMMARY")

    render_ok = sum(1 for r in render_results if r["status"] == "ok")
    render_fail = sum(1 for r in render_results if r["status"] == "fail")
    flip_match = sum(1 for f in flip_results if f["verdict"] == "match")
    flip_diff = sum(1 for f in flip_results if f["verdict"] == "different")

    print(f"\n  {C.BOLD}Render{C.RESET}   : {C.GREEN}{C.BOLD}{render_ok} OK{C.RESET}"
          + (f"  {C.RED}{C.BOLD}{render_fail} FAILED{C.RESET}" if render_fail else ""))
    if flip_results:
        print(f"  {C.BOLD}FLIP{C.RESET}     : {C.GREEN}{C.BOLD}{flip_match} MATCH{C.RESET}"
              + (f"  {C.YELLOW}{C.BOLD}{flip_diff} DIFFERENT{C.RESET}" if flip_diff else ""))
    print(f"  {C.BOLD}Time{C.RESET}     : {C.CYAN}{fmt_time(total_elapsed)}{C.RESET}")
    print(f"  {C.BOLD}Results{C.RESET}  : {C.DIM}{results_dir}{C.RESET}")
    print(f"\n  {SEP}")

    if render_fail:
        verdict = f"  {C.RED}{C.BOLD}FAILED — {render_fail} render(s) did not complete{C.RESET}"
        code = 2
    elif flip_diff:
        verdict = f"  {C.YELLOW}{C.BOLD}DIFFERENT — {flip_diff} scene(s) vary across GPUs{C.RESET}"
        code = 1
    else:
        verdict = f"  {C.GREEN}{C.BOLD}ALL SCENES MATCH across GPUs{C.RESET}"
        code = 0
    print(verdict)
    print(f"  {SEP}\n")

    return code


if __name__ == "__main__":
    sys.exit(main())
