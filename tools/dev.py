#!/usr/bin/env python3
"""Project-local CMake workflow helper.

Usage: python tools/dev.py {configure,build,test,package,clean}
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BUILD = ROOT / "build" / "dev"
EXCLUDED_DIRS = {
    ".git", ".vs", ".vscode", ".idea", ".cache", ".venv", "venv", "__pycache__",
    ".pytest_cache", ".mypy_cache", ".ruff_cache", "dist", "output", "coverage", "logs", "stage", "build", "cmake-build-debug",
    "cmake-build-release", "CMakeFiles",
}
EXCLUDED_SUFFIXES = {".pyc", ".pyo", ".o", ".a", ".so", ".dll", ".dylib", ".exe"}


def run(command: list[str]) -> None:
    print("+", " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def configure(build_dir: Path, config: str, extra: list[str]) -> None:
    run(["cmake", "-S", str(ROOT), "-B", str(build_dir), f"-DCMAKE_BUILD_TYPE={config}", *extra])


def build(build_dir: Path, config: str) -> None:
    run(["cmake", "--build", str(build_dir), "--config", config, "--parallel"])


def test(build_dir: Path, config: str) -> None:
    run(["ctest", "--test-dir", str(build_dir), "-C", config, "--output-on-failure"])


def create_package(destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination = destination.resolve()
    entries = []
    for path in ROOT.rglob("*"):
        relative = path.relative_to(ROOT)
        if not path.is_file() or path.is_symlink() or path.resolve() == destination:
            continue
        if any(part in EXCLUDED_DIRS or part.startswith("build-") for part in relative.parts):
            continue
        if path.suffix.lower() in EXCLUDED_SUFFIXES:
            continue
        if path.name in {"CMakeCache.txt", "compile_commands.json", ".DS_Store"}:
            continue
        entries.append((path, relative))
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path, relative in sorted(entries, key=lambda pair: pair[1].as_posix().casefold()):
            archive.write(path, Path(ROOT.name) / relative)
    print(f"Package created: {destination} ({len(entries)} files)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("configure", "build", "test", "package", "clean"))
    parser.add_argument("--build-dir", type=Path, default=DEFAULT_BUILD)
    parser.add_argument("--config", choices=("Debug", "Release", "RelWithDebInfo", "MinSizeRel"), default="Debug")
    parser.add_argument("--cmake-arg", action="append", default=[], help="Additional -D CMake definition; may be repeated")
    parser.add_argument("--output", type=Path, help="ZIP destination for package command")
    args = parser.parse_args()
    build_dir = args.build_dir if args.build_dir.is_absolute() else ROOT / args.build_dir

    try:
        if args.command == "clean":
            if build_dir.exists():
                shutil.rmtree(build_dir)
                print(f"Removed {build_dir}")
        elif args.command == "configure":
            configure(build_dir, args.config, args.cmake_arg)
        elif args.command == "build":
            if not (build_dir / "CMakeCache.txt").exists():
                configure(build_dir, args.config, args.cmake_arg)
            build(build_dir, args.config)
        elif args.command == "test":
            if not (build_dir / "CMakeCache.txt").exists():
                configure(build_dir, args.config, args.cmake_arg)
            build(build_dir, args.config)
            test(build_dir, args.config)
        elif args.command == "package":
            destination = args.output or ROOT.parent / "dist" / f"{ROOT.name}.zip"
            if not destination.is_absolute():
                destination = ROOT / destination
            create_package(destination)
    except (OSError, subprocess.CalledProcessError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
