"""Assemble an x64 Windows toolchain. No links to the build tree are required."""

import argparse
import shutil
import subprocess
import sys
import tempfile
from importlib.metadata import distribution
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]


def freeze_cli(destination):
    # Expose only scpp.exe on PATH. Keep its Python runtime in _internal.
    # Use an empty dist directory instead of replacing an installed application.
    with tempfile.TemporaryDirectory(prefix="scpp-freeze-") as temp:
        subprocess.run(
            [
                sys.executable,
                "-m",
                "PyInstaller",
                "--onedir",
                "--noupx",
                "--log-level",
                "WARN",
                "--name",
                "scpp",
                "--paths",
                REPO / "scpp/cli",
                REPO / "scpp/cli/scpp",
            ],
            cwd=temp,
            check=True,
        )
        shutil.copytree(Path(temp) / "dist/scpp", destination, dirs_exist_ok=True)


def stage(build, sdk):
    root = build / "scpp"
    bindir = root / "bin"
    tools = root / "tools"
    tools.mkdir(parents=True, exist_ok=True)
    for tool in ("clang", "clang-scan-deps", "clang-format", "lld"):
        dest = "lld-link" if tool == "lld" else tool
        shutil.copy2(build / "bin" / (tool + ".exe"), tools / (dest + ".exe"))
    for src, dest in (
        (build / "lib/clang/24/include", "lib/clang/24/include"),
        (sdk / "include/c++/v1", "include/c++/v1"),
        (sdk / "share/libc++/v1", "share/modules"),
        (REPO / "safe-cxx-std", "share/safe-cxx-std"),
        (REPO / "scpp/cli/adapters", "bin/adapters"),
    ):
        shutil.copytree(src, root / dest, dirs_exist_ok=True)
    shutil.copy2(sdk / "lib/libc++.lib", root / "lib")
    shutil.copy2(REPO / "LICENSE.TXT", root)
    shutil.copy2(REPO / "libcxx/LICENSE.TXT", root / "libcxx-LICENSE.TXT")
    # Only the loader entry point used by the reviewed adapter is imported.
    # vulkan-1.dll comes from the user's graphics driver.
    definition = REPO / "scpp/windows/vulkan-1.def"
    subprocess.run(
        [
            tools / "lld-link.exe",
            "/lib",
            "/machine:x64",
            f"/def:{definition}",
            f"/out:{root / 'lib/vulkan-1.lib'}",
        ],
        check=True,
    )
    shutil.copy2(Path(sys.base_prefix) / "LICENSE.txt", root / "Python-LICENSE.txt")
    installer = distribution("pyinstaller")
    license_file = next(p for p in installer.files if p.name == "COPYING.txt")
    shutil.copy2(license_file.locate(), root / "PyInstaller-COPYING.txt")
    freeze_cli(bindir)
    subprocess.run([bindir / "scpp.exe", "--help"], check=True)
    print(f"Staged Windows x64 tools in {root}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("build", type=Path)
    parser.add_argument("sdk", type=Path)
    args = parser.parse_args()
    stage(args.build.resolve(), args.sdk.resolve())
