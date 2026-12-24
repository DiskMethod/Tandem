"""Format Tandem's C sources and Go launcher with clang-format 21 and gofmt."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def sources(folders, suffixes):
    return sorted(
        path.relative_to(ROOT)
        for folder in folders
        for path in (ROOT / folder).rglob("*")
        if path.suffix in suffixes and path.is_file() and not path.is_symlink()
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report differences without editing")
    args = parser.parse_args()

    formatter = shutil.which("clang-format-21") or shutil.which("clang-format")
    if formatter:
        command = [formatter]
    elif sys.platform == "darwin" and shutil.which("xcrun"):
        command = ["xcrun", "clang-format"]
    else:
        parser.error("clang-format not found (Tandem uses clang-format 21)")

    go_files = sources(("launcher",), {".go"})
    gofmt = shutil.which("gofmt")
    if go_files and not gofmt:
        parser.error("gofmt not found (included with Go)")
    command += ["--dry-run", "--Werror"] if args.check else ["-i"]
    files = sources(("src", "tests", "tools"), {".c", ".h", ".inc"})
    # Keep command lines short enough for Windows.
    failed = False
    for start in range(0, len(files), 100):
        result = subprocess.run([*command, *files[start : start + 100]], cwd=ROOT)
        if result.returncode:
            failed = True
    if not go_files:
        return int(failed)
    # gofmt -l reports differences on stdout but exits successfully.
    result = subprocess.run(
        [gofmt, "-l" if args.check else "-w", *go_files], cwd=ROOT, stdout=subprocess.PIPE
    )
    if result.stdout:
        sys.stdout.buffer.write(result.stdout)
    return int(failed or result.returncode != 0 or bool(result.stdout))


if __name__ == "__main__":
    sys.exit(main())
