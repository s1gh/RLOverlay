"""Check tracked sources with the same formatters used by CI and Neovim."""

import argparse
import os
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="Apply formatting instead of checking it")
    args = parser.parse_args()
    os.chdir(Path(__file__).resolve().parents[1])

    def run(patterns, check, write):
        command = (write if args.write else check).split()
        paths = subprocess.check_output(["git", "ls-files", "-z", "--", *patterns])
        files = [os.fsdecode(path) for path in paths.split(b"\0") if path and os.path.isfile(path)]
        if not files:
            return True
        print(f"{command[0]} · {len(files)} files", flush=True)
        try:
            return subprocess.run([*command, *files]).returncode == 0
        except FileNotFoundError:
            parser.error(f"{command[0]} is missing from PATH. See docs/development/README.md#formatting.")

    cpp = ["*.cpp", "*.h", "*.hpp", "*.cc", "*.c"]
    ok = run(cpp, "clang-format --dry-run --Werror", "clang-format -i")
    ok &= run(["*.lua"], "stylua --verify --check", "stylua --verify")
    ok &= run(["*.py"], "ruff check --select I", "ruff check --select I --fix")
    ok &= run(["*.py"], "ruff format --check", "ruff format")
    ok &= run(["*.json"], "biome format", "biome format --write")
    if not ok:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
