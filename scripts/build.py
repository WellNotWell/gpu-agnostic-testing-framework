#!/usr/bin/env python3
"""
build.py — Build all renderers (and flip tools) for the thesis project.

Usage:
    python scripts/build.py                  # Release build
    python scripts/build.py --config Debug   # Debug build
    python scripts/build.py --jobs 4         # Limit parallel jobs
"""

import argparse
import os
import shutil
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

RENDERER_TARGETS = [
    "GrazingSpec",
    "PathTracer",
    "Supernova",
    "HelloTriangle",
    "GrassField",
    "ToxicShadows",
]

ALL_TARGETS = RENDERER_TARGETS + ["flip_tool", "flip_tool_2"]

SEP = "─" * 72
SEP2 = "═" * 72


def banner(text: str) -> None:
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}{C.CYAN}{text}{C.RESET}")
    print(f"{SEP2}")


def step(text: str) -> None:
    print(f"\n  {C.BOLD}{text}{C.RESET}")
    print(f"  {SEP[:len(text) * 10]}")


def ok(text: str) -> None: print(f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  {text}")


def fail(text: str) -> None: print(f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {text}", file=sys.stderr)


def warn(text: str) -> None: print(f"  [{C.YELLOW}{C.BOLD}WARN{C.RESET}]  {text}")


def info(text: str) -> None: print(f"          {C.DIM}{text}{C.RESET}")


def find_vs_vcvars() -> str | None:
    """Return path to vcvars64.bat, or None if not found."""
    vswhere = r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    if not os.path.exists(vswhere):
        return None
    result = subprocess.run(
        [vswhere, "-latest", "-property", "installationPath"],
        capture_output=True, text=True
    )
    vs_path = result.stdout.strip()
    vcvars = os.path.join(vs_path, r"VC\Auxiliary\Build\vcvars64.bat")
    return vcvars if os.path.exists(vcvars) else None


def cmake_available() -> bool:
    return shutil.which("cmake") is not None


def run_cmake_configure(build_dir: str, config: str) -> bool:
    """Run cmake configure if CMakeCache.txt is missing."""
    cache = os.path.join(build_dir, "CMakeCache.txt")
    if os.path.exists(cache):
        return True

    os.makedirs(build_dir, exist_ok=True)
    cmd = [
        "cmake",
        "-S", PROJECT_ROOT,
        "-B", build_dir,
        f"-DCMAKE_BUILD_TYPE={config}",
        "-G", "Ninja",
    ]
    print(f"\n  Running: {' '.join(cmd)}\n")
    result = subprocess.run(cmd, cwd=PROJECT_ROOT)
    return result.returncode == 0


def run_build(build_dir: str, targets: list[str], jobs: int | None) -> tuple[list[str], list[str]]:
    """Build given targets. Returns (succeeded, failed) lists."""
    succeeded, failed = [], []

    for target in targets:
        cmd = ["cmake", "--build", build_dir, "--target", target]
        if jobs:
            cmd += ["--", f"-j{jobs}"]

        t0 = time.perf_counter()
        print(f"  [{C.YELLOW}{C.BOLD} .. {C.RESET}]  Building {C.CYAN}{target:<22}{C.RESET}", end="", flush=True)
        result = subprocess.run(cmd, cwd=PROJECT_ROOT, capture_output=True, text=True)
        elapsed = time.perf_counter() - t0

        if result.returncode == 0:
            print(
                f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  {C.CYAN}{target}{C.RESET} finished in {C.DIM}{elapsed:.1f}s{C.RESET}\n")
            succeeded.append(target)
        else:
            print(
                f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  {C.RED}{target}{C.RESET} failed in {C.DIM}{elapsed:.1f}s{C.RESET}")
            for line in result.stdout.splitlines() + result.stderr.splitlines():
                if any(tok in line for tok in ("error", "FAILED", "Error")):
                    info(line.strip())
            failed.append(target)

    return succeeded, failed


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Build all thesis renderers and FLIP tools.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=textwrap.dedent("""\
            Examples:
              python scripts/build.py
              python scripts/build.py --config Debug
              python scripts/build.py --targets GrazingSpec Supernova
        """),
    )
    parser.add_argument(
        "--config", choices=CONFIGS.keys(), default="Release",
        help="CMake build configuration (default: Release)",
    )
    parser.add_argument(
        "--targets", nargs="+", default=ALL_TARGETS,
        metavar="TARGET",
        help="Specific targets to build (default: all)",
    )
    parser.add_argument(
        "--jobs", type=int, default=None, metavar="N",
        help="Parallel job count passed to ninja (default: auto)",
    )
    args = parser.parse_args()

    build_dir = os.path.join(PROJECT_ROOT, CONFIGS[args.config])

    banner(f"Thesis — Build  [{args.config}]")
    print(f"\n  Project    : {PROJECT_ROOT}")
    print(f"  Build dir  : {build_dir}")
    print(f"  Targets    : {', '.join(args.targets)}")

    if not cmake_available():
        fail("cmake not found on PATH. Install CMake and retry.")
        return 1

    # Warn if no MSVC environment (Windows only)
    if sys.platform == "win32" and os.environ.get("VCINSTALLDIR") is None:
        vcvars = find_vs_vcvars()
        if vcvars:
            print()
            warn("MSVC environment not initialised.")
            info("Run this first, or use the VS Developer PowerShell:")
            info(f'& "{vcvars}"')

    # Configure if needed
    step("Configure")
    if not run_cmake_configure(build_dir, args.config):
        fail("CMake configure failed.")
        return 1
    ok("Configure")

    # Build
    step("Build")
    t_start = time.perf_counter()
    succeeded, failed = run_build(build_dir, args.targets, args.jobs)
    total = time.perf_counter() - t_start

    print(f"\n{SEP2}")
    print(f"  {C.BOLD}SUMMARY{C.RESET}")
    print(f"{SEP2}\n")
    print(f"  {C.BOLD}{'Target':<24} {'Result'}{C.RESET}")
    print(f"  {SEP[:24]} {SEP[:10]}")

    for t in args.targets:
        if t in succeeded:
            print(f"  {t:<24} {C.GREEN}{C.BOLD}OK{C.RESET}")
        elif t in failed:
            print(f"  {t:<24} {C.RED}{C.BOLD}FAILED{C.RESET}")
        else:
            print(f"  {t:<24} {C.DIM}skipped{C.RESET}")

    print(f"\n  Total build time : {total:.1f}s")

    bin_dir = os.path.join(build_dir, "bin")
    if os.path.isdir(bin_dir):
        exes = [f for f in os.listdir(bin_dir) if f.endswith(".exe")]
        print(f"  Output dir       : {C.DIM}{bin_dir}{C.RESET}")
        print(f"  Executables      : {C.DIM}{', '.join(sorted(exes))}{C.RESET}")

    if not failed:
        print(f"\n  {C.GREEN}{C.BOLD}ALL TARGETS BUILT SUCCESSFULLY{C.RESET}")
    else:
        print(f"\n  {C.RED}{C.BOLD}{len(failed)} TARGET(S) FAILED{C.RESET}")

    print(f"{SEP2}\n")

    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
