#!/usr/bin/env python3
"""
render_gpu.py — Render all scenes on a chosen GPU and save results.

Usage:
    python scripts/render_gpu.py                    # prompts to pick GPU
    python scripts/render_gpu.py --gpu 1            # use GPU index 1 directly
    python scripts/render_gpu.py --config Debug     # use Debug build
    python scripts/render_gpu.py --width 2560 --height 1440
    python scripts/render_gpu.py --scenes GrazingSpec Supernova
"""

import argparse
import os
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


def banner(text: str) -> None:
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}{C.CYAN}{text}{C.RESET}")
    print(f"{SEP2}")


def warn(text: str) -> None: print(f"  [{C.YELLOW}{C.BOLD}WARN{C.RESET}]  {text}")


def fail(text: str) -> None: print(f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {text}", file=sys.stderr)


def list_gpus(probe_exe: str) -> list[dict]:
    """
    Run a renderer with --list-adapters and parse its output.
    Returns a list of dicts: {index: int, name: str, raw: str}.
    Expected line format:  [0] NVIDIA GeForce RTX 3060 Ti  (VRAM: 8192 MB)
    """
    import re
    adapters = []
    try:
        result = subprocess.run(
            [probe_exe, "--list-adapters"],
            capture_output=True, text=True, timeout=10
        )
        for line in (result.stdout + result.stderr).splitlines():
            m = re.match(r"\s*\[(\d+)\]\s+(.+?)\s*(?:\(VRAM.*)?$", line)
            if m:
                idx = int(m.group(1))
                name = m.group(2).strip()
                adapters.append({"index": idx, "name": name, "raw": line.strip()})
    except Exception as exc:
        warn(f"Could not query adapters: {exc}")
    return adapters


def sanitize_name(name: str) -> str:
    """Convert a GPU description to a safe filename component."""
    import re
    name = re.sub(r"\(R\)|\(TM\)|\(C\)", "", name, flags=re.IGNORECASE)
    name = re.sub(r"[^A-Za-z0-9]+", "_", name)
    return name.strip("_")


def get_gpu_name(probe_exe: str, gpu_index: int) -> str:
    """Return sanitized GPU name for the given adapter index, or 'gpu{N}' fallback."""
    adapters = list_gpus(probe_exe)
    for a in adapters:
        if a["index"] == gpu_index:
            return sanitize_name(a["name"])
    return f"gpu{gpu_index}"


def pick_gpu(probe_exe: str) -> int:
    """
    Print available GPUs and ask the user to pick one.
    Returns the chosen adapter index.
    """
    print(f"\n{SEP}")
    print(f"  {C.BOLD}Available GPU adapters:{C.RESET}")
    print(SEP)

    adapters = list_gpus(probe_exe)
    if adapters:
        for a in adapters:
            raw_colored = a['raw'].replace(f"[{a['index']}]", f"[{C.CYAN}{C.BOLD}{a['index']}{C.RESET}]")
            print(f"    {raw_colored}")
    else:
        print(f"    {C.DIM}(could not retrieve adapter list){C.RESET}")

    print(SEP)
    print()

    while True:
        raw = input(f"  {C.YELLOW}Enter GPU index to render on:{C.RESET} ").strip()
        if raw.isdigit():
            return int(raw)
        print(f"  {C.RED}Please enter a non-negative integer.{C.RESET}")


def run_renderer(exe: str, gpu: int, out_file: str,
                 width: int, height: int) -> tuple[bool, float]:
    """Run one renderer. Returns (success, elapsed_seconds)."""
    os.makedirs(os.path.dirname(out_file), exist_ok=True)
    cmd = [
        exe,
        "--adapter", str(gpu),
        "--output", out_file,
        "--width", str(width),
        "--height", str(height),
    ]
    t0 = time.perf_counter()
    result = subprocess.run(cmd, capture_output=True, text=True)
    elapsed = time.perf_counter() - t0
    return result.returncode == 0, elapsed


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Render all scenes on a selected GPU.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=textwrap.dedent("""\
            Examples:
              python scripts/render_gpu.py
              python scripts/render_gpu.py --gpu 0
              python scripts/render_gpu.py --gpu 1 --width 2560 --height 1440
              python scripts/render_gpu.py --scenes GrazingSpec Supernova --gpu 0
        """),
    )
    parser.add_argument(
        "--gpu", type=int, default=None, metavar="INDEX",
        help="GPU adapter index. If omitted, a list is shown and you choose interactively.",
    )
    parser.add_argument(
        "--config", choices=CONFIGS.keys(), default="Release",
        help="Build configuration to pick executables from (default: Release)",
    )
    parser.add_argument(
        "--width", type=int, default=1920, help="Render width  (default: 1920)")
    parser.add_argument(
        "--height", type=int, default=1080, help="Render height (default: 1080)")
    parser.add_argument(
        "--out-dir", default=None, metavar="DIR",
        help="Output directory (default: <project>/results)",
    )
    parser.add_argument(
        "--scenes", nargs="+", default=None, metavar="NAME",
        choices=[s["name"] for s in SCENES],
        help="Scene(s) to render (default: all). "
             f"Choices: {', '.join(s['name'] for s in SCENES)}",
    )
    args = parser.parse_args()

    build_dir = os.path.join(PROJECT_ROOT, CONFIGS[args.config])
    bin_dir = os.path.join(build_dir, "bin")
    results_dir = args.out_dir or os.path.join(PROJECT_ROOT, "results")

    # Filter scenes
    scenes = (
        [s for s in SCENES if s["name"] in args.scenes]
        if args.scenes else SCENES
    )

    # Check bin dir exists
    if not os.path.isdir(bin_dir):
        fail(f"Binary directory not found: {bin_dir}")
        print(f"          Run  {C.CYAN}python scripts/build.py --config {args.config}{C.RESET}  first.")
        return 1

    # Pick a probe executable to enumerate adapters (GrazingSpec is headless, fast)
    probe_exe = os.path.join(bin_dir, "GrazingSpec.exe")
    if not os.path.exists(probe_exe):
        # fall back to any renderer
        for s in SCENES:
            candidate = os.path.join(bin_dir, s["exe"])
            if os.path.exists(candidate):
                probe_exe = candidate
                break

    # Resolve GPU index
    gpu_index = args.gpu if args.gpu is not None else pick_gpu(probe_exe)

    # Resolve GPU name for filenames
    gpu_name = get_gpu_name(probe_exe, gpu_index)

    banner(f"Render on GPU {gpu_index}: {gpu_name}  [{args.config}]  {args.width}x{args.height}")
    print(f"  Output dir : {C.DIM}{results_dir}{C.RESET}\n")

    os.makedirs(results_dir, exist_ok=True)

    succeeded, failed, skipped = [], [], []
    t_total = time.perf_counter()

    print(f"  {'Scene':<18}  {'Status':<8}  {'Time':>6}  Output file")
    print(f"  {'─' * 18}  {'─' * 8}  {'─' * 6}  {'─' * 30}")

    for scene in scenes:
        exe = os.path.join(bin_dir, scene["exe"])
        out_file = os.path.join(results_dir,
                                f"{scene['name']}_{gpu_name}.{scene['ext']}")

        if not os.path.exists(exe):
            print(f"  {scene['name']:<18}  {'SKIP':<8}  {'—':>6}  (exe not found)")
            skipped.append(scene["name"])
            continue

        print(f"  {scene['name']:<18}  {'...':<8}  {'':>6}", end="\r", flush=True)
        ok, elapsed = run_renderer(exe, gpu_index, out_file,
                                   args.width, args.height)

        out_leaf = os.path.basename(out_file)
        if ok:
            print(
                f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  {C.CYAN}{scene['name']:<16}{C.RESET} finished in {C.DIM}{elapsed:>5.1f}s{C.RESET} -> {C.DIM}{out_leaf}{C.RESET}\n")
            succeeded.append(scene["name"])
        else:
            print(
                f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {C.RED}{scene['name']:<16}{C.RESET} failed in {C.DIM}{elapsed:>5.1f}s{C.RESET}\n")
            failed.append(scene["name"])

    total_elapsed = time.perf_counter() - t_total

    # Summary
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}SUMMARY — GPU {C.CYAN}{gpu_index}{C.RESET}")
    print(f"{SEP2}\n")

    print(f"  {C.GREEN}{C.BOLD}OK{C.RESET}      : {len(succeeded)}  {C.DIM}{succeeded}{C.RESET}")
    if skipped:
        print(f"  {C.DIM}{C.BOLD}Skipped{C.RESET} : {len(skipped)}  {C.DIM}{skipped}{C.RESET}")
    if failed:
        print(f"  {C.RED}{C.BOLD}Failed{C.RESET}  : {len(failed)}  {C.RED}{failed}{C.RESET}")

    print(f"\n  Total   : {total_elapsed:.1f}s")
    print(f"  Results : {C.DIM}{results_dir}{C.RESET}")

    if not failed:
        print(f"\n  {C.GREEN}{C.BOLD}ALL SCENES RENDERED SUCCESSFULLY{C.RESET}")
    else:
        print(f"\n  {C.RED}{C.BOLD}{len(failed)} SCENE(S) FAILED{C.RESET}")

    print(f"{SEP2}\n")

    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
