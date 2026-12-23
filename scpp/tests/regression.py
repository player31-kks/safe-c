"""Run the C++23 module probes, with no implicit includes or macro injection."""

import signal
import subprocess
import sys
import tempfile
from pathlib import Path

from cases import API, CORE, IMPL, SEQ, SEQ_IMPL, STL

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "cli"))
from toolchain import EXE, WINDOWS, Toolchain

VERSION = "static_assert(__cplusplus >= 202302L);\n"
STD = "import std;\n"


def refs(*names):
    return [f"-fmodule-file={name}={name}.pcm" for name in names]


class Suite:
    def __init__(self, root, work):
        self.tools = Toolchain(root)
        self.cc = [*self.tools.cxx, "-fno-color-diagnostics"]
        self.work = work
        self.std = self.tools.std

    def source(self, path, code):
        (self.work / path).write_text(code)
        return path

    def compile(self, *args, expect=None):
        p = subprocess.run(
            [*self.cc, *args],
            check=False,
            cwd=self.work,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=240,
        )
        errors = [line for line in p.stderr.splitlines() if "error:" in line]
        if expect:
            if p.returncode == 1 and errors and all(f"[{expect}]" in e for e in errors):
                return
        elif p.returncode == 0:
            return
        raise RuntimeError(f"{p.args} expected {expect or 'success'}\n{p.stdout}{p.stderr}")

    def module(self, name, code, deps=(), expect=None):
        filename = self.source(name + ".cppm", f"export module {name};\n" + code)
        self.compile(*refs(*deps), "--precompile", filename, "-o", name + ".pcm", expect=expect)

    def object(self, name, deps=()):
        self.compile(*refs(*deps), "-c", name + ".pcm", "-o", name + ".o")

    def execute(self, name, deps, objects):
        main = self.source("main.cpp", f"import {name};\nint main() {{ return run(); }}\n")
        self.object(name, deps)
        exe = self.work / (name + EXE)
        self.compile(*refs(*deps, name), main, name + ".o", *objects, *self.tools.link, "-o", exe)
        subprocess.run([exe], cwd=self.work, timeout=15, check=True)

    def cases(self, name, api, impl, cases, uses_std=False):
        deps = ["std"] if uses_std else []
        imports = STD if uses_std else ""
        headers = (
            "#include <expected>\n#include <optional>\n#include <vector>\n#include <span>\n"
            if uses_std
            else ""
        )
        self.module(name, imports + VERSION + "export {\n" + api + "}\n", deps)
        self.object(name, deps)
        deps.append(name)
        cpp = self.source(name + ".cpp", f"module {name};\n" + imports + impl)
        self.compile(*refs(*deps), "-c", cpp, "-o", name + "_impl.o")
        objects = [n + ".o" for n in deps] + [name + "_impl.o"]
        for key, (expected, body) in cases.items():
            single = self.source(key + ".cpp", headers + VERSION + api + impl + body)
            self.compile("-fsyntax-only", single, expect=expected)
            mod = "case_" + key
            self.module(
                mod, imports + f"import {name};\n" + VERSION + "export " + body, deps, expected
            )
            if not expected:
                self.execute(mod, deps, objects)
            print(f"PASS {key} (single and module): {expected or 'accepted'}", flush=True)

    def windows_smoke(self):
        # Exercise both fixtures used by upstream package-windows.ps1.
        utils = Path(__file__).resolve().parents[2] / "clang/utils"
        exe = self.work / "hello.exe"
        self.compile(utils / "safe-c/smoke/hello.cpp", *self.tools.link, "-o", exe)
        p = subprocess.run([exe], capture_output=True, timeout=15, check=True)
        if p.stdout.strip() != b"hello, safe c++":
            raise RuntimeError("unexpected Windows smoke output")
        bad = utils / "safe-cxx/spike/bad/b01-push-back.cpp"
        p = subprocess.run(
            [*self.cc, "-fsyntax-only", bad], capture_output=True, timeout=60, check=False
        )
        if (
            p.returncode != 1
            or b"points into 'v', which a later call may move or free" not in p.stderr
        ):
            raise RuntimeError(f"missing vector invalidation diagnostic: {p.stderr!r}")
        print("PASS Windows package smoke (hello and invalidated reference)")

    def run(self):
        if WINDOWS:
            self.windows_smoke()
        self.cases("api", API, IMPL, CORE)
        wrong = self.source("wrong.cpp", "module api;\n" + IMPL.replace("return a;", "return b;"))
        self.compile(*refs("api"), "-fsyntax-only", wrong, expect="SCX0215")
        print("PASS wrong_contract")
        self.module(
            "relay",
            "import api;\nexport const int& relay_view("
            "const int& x [[clang::lifetimebound]]) { return view(x); }\n",
            ["api"],
        )
        self.object("relay", ["api"])
        for key, expr, expect in [("chain_live", "a", None), ("chain_expired", "42", "SCX0215")]:
            deps = ["api", "relay"]
            self.module(
                key,
                "import relay;\nexport int run() { int a=1; "
                f"const int& r=relay_view({expr}); return r-1; }}\n",
                deps,
                expect,
            )
            if not expect:
                self.execute(key, deps, ["api.o", "api_impl.o", "relay.o"])
            print("PASS", key)
        self.compile("-Wno-reserved-module-identifier", "--precompile", self.std, "-o", "std.pcm")
        self.object("std")
        self.cases("seq", SEQ, SEQ_IMPL, STL, True)
        # One more guard: std::vector must still trap at runtime, even via import.
        src = self.source(
            "bounds.cpp",
            STD + "int main(int argc, char**) { std::vector<int> v{0}; return v[argc]; }\n",
        )
        exe = self.work / ("bounds" + EXE)
        self.compile(*refs("std"), src, "std.o", *self.tools.link, "-o", exe)
        if WINDOWS:
            import ctypes

            # Suppress Windows Error Reporting UI for this intentional UD2 trap.
            ctypes.windll.kernel32.SetErrorMode(0x0002)
            traps = (0xC000001D,)  # STATUS_ILLEGAL_INSTRUCTION
        else:
            traps = (-signal.SIGILL, -signal.SIGTRAP, -signal.SIGABRT)
        rc = subprocess.run([exe], cwd=self.work, timeout=15, check=False).returncode
        if rc not in traps:
            raise RuntimeError(f"expected libc++ bounds trap, got {rc:#x}")
        print(f"PASS imported vector bounds trap ({rc:#x})")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="scpp-test-") as folder:
        Suite(Path(sys.argv[1]).resolve(), Path(folder)).run()
