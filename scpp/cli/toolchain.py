"""Shared driver configuration for the CLI and the integration tests."""

import os
from pathlib import Path

WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
FLAGS = ["-std=c++23", "-Qunused-arguments"]


class Toolchain:
    def __init__(self, root: Path):
        self.root = root
        self.bin = root / ("tools" if WINDOWS else "bin")
        self.clang = self.bin / ("clang" + EXE)
        self.scanner = self.bin / ("clang-scan-deps" + EXE)
        self.formatter = self.bin / ("clang-format" + EXE)
        self.std = root / "share/modules/std.cppm"
        self.notes = root / "lib/clang/24/include/safecxx-std.apinotes"
        if WINDOWS:
            # libc++ is built for the DLL CRT and ISO wide stdio. Never
            # silently fall back to the MSVC STL or its unchecked containers.
            self.cxx = [
                self.clang,
                "--driver-mode=g++",
                "--target=x86_64-pc-windows-msvc",
                "-fsafe-cxx",
                "-nostdinc++",
                "-isystem",
                root / "include/c++/v1",
                "-isystem",
                root / "share/safe-cxx-std",
                "-D_CRT_STDIO_ISO_WIDE_SPECIFIERS=1",
                "-fms-runtime-lib=dll",
                *FLAGS,
            ]
            self.scan = self.cxx
            self.link = [
                "-fuse-ld=lld",
                root / "lib/libc++.lib",
                "-Xlinker",
                "/nodefaultlib:libcmt",
            ]
            self.vulkan = root / "lib/vulkan-1.lib"
        else:
            self.cxx = [self.bin / "safec++", *FLAGS]
            self.scan = [self.bin / "clang++", "-fsafe-cxx", "-stdlib=libc++", *FLAGS]
            self.link = []
            self.vulkan = "-l:libvulkan.so.1"
