"""Stage a locally built Linux compiler with the matching Safe C SDK."""

import argparse
import os
from pathlib import Path
import re
import shutil

REPO = Path(__file__).resolve().parents[1]


def symlink(target, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.is_symlink():
        dest.unlink()
    dest.symlink_to(target.resolve(strict=True))


def stage(build, sdk):
    root = build / "scpp"
    bindir = root / "bin"
    bindir.mkdir(parents=True, exist_ok=True)
    # Clang discovers its resource dir from its real executable path.
    for name in ("clang", "clang-scan-deps"):
        binary = bindir / name
        binary.unlink(missing_ok=True)
        os.link((build / "bin" / name).resolve(strict=True), binary)
    symlink(bindir / "clang", bindir / "clang++")
    symlink(sdk / "bin/ld.lld", bindir / "ld.lld")
    symlink(sdk / "include", root / "include")
    symlink(sdk / "lib/x86_64-unknown-linux-gnu", root / "lib/x86_64-unknown-linux-gnu")
    symlink(sdk / "lib/clang/24/lib", root / "lib/clang/24/lib")
    symlink(build / "lib/clang/24/include", root / "lib/clang/24/include")
    symlink(REPO / "safe-cxx-std", root / "share/safe-cxx-std")
    shutil.copy2(REPO / "clang/utils/safe-cxx/safec++", bindir / "safec++")
    (bindir / "safec++").chmod(0o755)

    # Use libc++'s own list and template, exactly as in libcxx/modules.
    modules = REPO / "libcxx/modules"
    dest = root / "share/modules"
    dest.mkdir(parents=True, exist_ok=True)
    symlink(modules / "std", dest / "std")
    sources = (modules / "CMakeLists.txt").read_text()
    files = re.findall(r"^  (std/\w+\.inc)$", sources, re.M)
    if "std/expected.inc" not in files:
        raise ValueError("Missing libc++ module sources")
    template = (modules / "std.cppm.in").read_text()
    includes = "".join(f'#include "{f}"\n' for f in files)
    (dest / "std.cppm").write_text(
        template.replace("@LIBCXX_MODULE_STD_INCLUDE_SOURCES@", includes)
    )
    shutil.copytree(
        REPO / "scpp/cli", bindir, dirs_exist_ok=True, ignore=shutil.ignore_patterns("__pycache__")
    )
    formatter = shutil.which("clang-format")
    if formatter:
        symlink(Path(formatter), bindir / "clang-format")
    print(root)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("build", type=Path)
    parser.add_argument("sdk", type=Path)
    args = parser.parse_args()
    stage(args.build.resolve(), args.sdk.resolve())
