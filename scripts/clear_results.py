#!/usr/bin/env python3
import os
import shutil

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
RESULTS_DIR = os.path.join(PROJECT_ROOT, "results")

EXEMPT_FILES = {".gitkeep", ".gitignore", "comparison_results.csv"}

SEP = f"{C.DIM}─{C.RESET}" * 72
SEP2 = f"{C.BLUE}{C.BOLD}═{C.RESET}" * 72


def main():
    print(f"\n{SEP2}")
    print(f"  {C.BOLD}{C.CYAN}Thesis — Clean Results{C.RESET}")
    print(f"{SEP2}\n")

    print(f"  {C.BOLD}Target dir{C.RESET} : {C.DIM}{RESULTS_DIR}{C.RESET}\n")

    if not os.path.exists(RESULTS_DIR):
        print(f"  [{C.RED}{C.BOLD}ERR!{C.RESET}]  Directory not found! Check the path above.\n")
        return

    items = os.listdir(RESULTS_DIR)
    items_to_delete = [item for item in items if item not in EXEMPT_FILES and not item.startswith("bench")]

    if not items_to_delete:
        print(f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  Directory is already clean.\n")
        return

    print(f"  {C.BOLD}Found {C.CYAN}{len(items_to_delete)}{C.RESET}{C.BOLD} item(s) to delete...{C.RESET}")
    print(SEP)

    count = 0
    for item in items_to_delete:
        path = os.path.join(RESULTS_DIR, item)
        try:
            if os.path.isfile(path) or os.path.islink(path):
                os.remove(path)
            elif os.path.isdir(path):
                shutil.rmtree(path)

            count += 1
            print(f"  [{C.GREEN}{C.BOLD} OK {C.RESET}]  Deleted: {C.DIM}{item}{C.RESET}")
        except Exception as e:
            print(f"  [{C.RED}{C.BOLD}FAIL{C.RESET}]  Could not delete {C.RED}{item}{C.RESET}: {e}")

    print(f"\n  [{C.GREEN}{C.BOLD}DONE{C.RESET}]  Successfully cleaned {C.CYAN}{count}{C.RESET} items.")
    print(f"{SEP2}\n")


if __name__ == "__main__":
    main()
