"""Discover the named module graph using Clang's P1689 scanner."""

import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

from packages import install
from toolchain import EXE, WINDOWS, Toolchain

BIN = Path(sys.executable if getattr(sys, "frozen", False) else __file__).resolve().parent
TOOLS = Toolchain(BIN.parent)
OUT = Path(".scpp/build/windows-x64" if WINDOWS else ".scpp/build")


def capture(*cmd):
    return subprocess.run(
        cmd, stdout=subprocess.PIPE, text=True, encoding="utf-8", check=True
    ).stdout


def user_rule(path):
    # Read actual raw tokens. Comments and strings containing '#' are fine.
    lex = subprocess.run(
        [TOOLS.clang, "-cc1", "-std=c++23", "-dump-raw-tokens", path],
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    if re.search(r"^hash\s", lex.stderr, re.MULTILINE):
        raise ValueError(f"{path}: preprocessor directives are disabled, use import")
    data = capture(
        TOOLS.scanner,
        "-format=p1689",
        "--",
        *TOOLS.scan,
        "-c",
        path,
        "-o",
        "unit.o",
    )
    return json.loads(data)["rules"][0]


class Build:
    def __init__(self, dependencies, src, tests):
        self.providers = {"std": TOOLS.std}
        self.requires = {self.providers["std"]: []}
        self.includes = {TOOLS.std: ["-Wno-reserved-module-identifier"]}
        self.link_flags = list(TOOLS.link)
        self.implementations = []
        self.entries = [Path("src/main.cpp"), *tests]
        self.ready = set()
        self.units = {}
        OUT.mkdir(parents=True, exist_ok=True)
        for name, version in dependencies.items():
            headers = install(name, version)
            path = BIN / "adapters" / (name + ".cppm")
            self.providers["scpp." + name] = path
            self.includes[path] = ["-isystem", headers]
            self.requires[path] = []
            if name == "vulkan":
                self.link_flags.append(TOOLS.vulkan)
        for path in src + tests:
            rule = user_rule(path)
            self.requires[path] = [d["logical-name"] for d in rule.get("requires", [])]
            provide = rule.get("provides", [])
            if provide:
                name = provide[0]["logical-name"]
                if not re.fullmatch(r"[a-zA-Z_]\w*(?:\.[a-zA-Z_]\w*)*", name):
                    raise ValueError(f"{path}: use a named module without partitions")
                if path.suffix != ".cppm" or name in self.providers:
                    raise ValueError(f"{path}: expected a unique .cppm interface for {name}")
                self.providers[name] = path
            elif path not in self.entries:
                # A .cpp module implementation has an implicit dependency on its interface.
                if path.suffix != ".cpp" or not re.search(
                    r"^\s*module\s+[\w.]+\s*;", path.read_text(encoding="utf-8"), re.MULTILINE
                ):
                    raise ValueError(f"{path}: expected a module declaration")
                self.implementations.append(path)

    def compile(self, target, inputs, args):
        # Include the entire command and all transitive BMI inputs. Do not
        # publish a completion marker for a failed or interrupted compilation.
        marker = target.with_suffix(target.suffix + ".key")
        cmd = [*TOOLS.cxx, *args, "-o", target]
        key = hashlib.sha256()
        for a in cmd:
            key.update(str(a).encode() + b"\0")
        for f in dict.fromkeys([TOOLS.clang, TOOLS.cxx[0], TOOLS.notes, *inputs]):
            stat = f.stat()
            key.update(f"{f}:{stat.st_mtime_ns}:{stat.st_size}\n".encode())
        if target.is_file() and marker.is_file() and marker.read_text() == key.hexdigest():
            return
        marker.unlink(missing_ok=True)
        print("Building", target.name, flush=True)
        subprocess.run(cmd, check=True)
        marker.write_text(key.hexdigest())

    def imports(self, path, stack=()):
        result = {}
        for name in self.requires[path]:
            if name not in self.providers:
                raise ValueError(f"{path}: no provider for {name}")
            if name in stack:
                raise ValueError("cyclic imports: " + " -> ".join((*stack, name)))
            source = self.providers[name]
            pcm = OUT / (name + ".pcm")
            if name not in self.ready:
                deps = self.imports(source, (*stack, name))
                self.units[name] = deps
                self.compile(
                    pcm,
                    [source, *deps.values()],
                    [*self.includes.get(source, []), *refs(deps), "--precompile", source],
                )
                self.ready.add(name)
            result.update(self.units[name])
            result[name] = pcm
        return result

    def check(self):
        for name, src in self.providers.items():
            if src.is_relative_to("src"):
                deps = self.imports(src, (name,))
                subprocess.run([*TOOLS.cxx, *refs(deps), "-fsyntax-only", src], check=True)
        for path in self.implementations + self.entries:
            subprocess.run(
                [*TOOLS.cxx, *refs(self.imports(path)), "-fsyntax-only", path], check=True
            )

    def build(self, entry):
        objects = []
        needed = {}
        for path in [*self.implementations, entry]:
            deps = self.imports(path)
            needed.update(deps)
            obj = OUT / path.with_suffix(".o")
            obj.parent.mkdir(parents=True, exist_ok=True)
            self.compile(obj, [path, *deps.values()], [*refs(deps), "-c", path])
            objects.append(obj)
        for name, pcm in needed.items():
            deps = self.units[name]
            obj = pcm.with_suffix(".o")
            self.compile(obj, [pcm, *deps.values()], [*refs(deps), "-c", pcm])
            objects.append(obj)
        exe = OUT / entry.with_suffix(EXE)
        libs = [flag for flag in self.link_flags if isinstance(flag, Path)]
        self.compile(exe, [*objects, *libs], [*objects, *self.link_flags])
        return exe


def refs(modules):
    return [f"-fmodule-file={name}={path}" for name, path in modules.items()]
