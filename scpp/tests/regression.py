"""Run the C++23 module probes, with no implicit includes or macro injection."""

from pathlib import Path
import signal
import subprocess
import sys
import tempfile

from cases import API, IMPL, SEQ, SEQ_IMPL, CORE, STL

VERSION = "static_assert(__cplusplus >= 202302L);\n"
STD = "import std;\n"


def refs(*names):
    return [f"-fmodule-file={name}={name}.pcm" for name in names]


class Suite:
    def __init__(self, root, work):
        self.cc = [
            str(root / "bin/safec++"),
            "-std=c++23",
            "-Qunused-arguments",
            "-fno-color-diagnostics",
        ]
        self.work = work
        self.std = root / "share/modules/std.cppm"

    def source(self, path, code):
        (self.work / path).write_text(code)
        return path

    def compile(self, *args, expect=None):
        p = subprocess.run(
            [*self.cc, *args], cwd=self.work, capture_output=True, text=True, timeout=180
        )
        errors = [line for line in p.stderr.splitlines() if "error:" in line]
        if expect:
            if p.returncode == 1 and errors and all(f"[{expect}]" in e for e in errors):
                return
        elif p.returncode == 0:
            return
        raise RuntimeError(f"{p.args} expected {expect or 'success'}\n{p.stderr}")

    def module(self, name, code, deps=(), expect=None):
        filename = self.source(name + ".cppm", f"export module {name};\n" + code)
        self.compile(*refs(*deps), "--precompile", filename, "-o", name + ".pcm", expect=expect)

    def object(self, name, deps=()):
        self.compile(*refs(*deps), "-c", name + ".pcm", "-o", name + ".o")

    def execute(self, name, deps, objects):
        main = self.source("main.cpp", f"import {name};\nint main() {{ return run(); }}\n")
        self.object(name, deps)
        self.compile(*refs(*deps, name), main, name + ".o", *objects, "-o", name)
        subprocess.run(["./" + name], cwd=self.work, timeout=15, check=True)

    def cases(self, name, api, impl, cases, uses_std=False):
        deps = ["std"] if uses_std else []
        imports = STD if uses_std else ""
        headers = "#include <expected>\n#include <vector>\n#include <span>\n" if uses_std else ""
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

    def run(self):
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
        self.compile("--precompile", self.std, "-o", "std.pcm")
        self.object("std")
        self.cases("seq", SEQ, SEQ_IMPL, STL, True)
        # One more guard: std::vector must still trap at runtime, even via import.
        src = self.source(
            "bounds.cpp",
            STD + "int main(int argc, char**) { std::vector<int> v{0}; return v[argc]; }\n",
        )
        self.compile(*refs("std"), src, "std.o", "-o", "bounds")
        rc = subprocess.run(["./bounds"], cwd=self.work, timeout=15).returncode
        if rc not in (-signal.SIGILL, -signal.SIGTRAP, -signal.SIGABRT):
            raise RuntimeError(f"expected libc++ bounds trap, got {rc}")
        print("PASS imported vector bounds trap")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="scpp-test-") as folder:
        Suite(Path(sys.argv[1]).resolve(), Path(folder)).run()
