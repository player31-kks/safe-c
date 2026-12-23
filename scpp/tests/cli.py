"""CLI regression checks. With --packages, also exercise the pinned network inputs."""

import subprocess
import sys
import tempfile
from pathlib import Path


def main(scpp, packages):
    with tempfile.TemporaryDirectory(prefix="scpp-cli-") as temp:
        root = Path(temp) / "scpp \ud14c\uc2a4\ud2b8"
        root.mkdir()
        project = root / "game"

        def run(*args, fails_with=None):
            p = subprocess.run(
                [scpp, *args],
                check=False,
                cwd=project if project.exists() else root,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=240,
            )
            if (not fails_with and p.returncode) or (
                fails_with and (not p.returncode or fails_with not in p.stdout)
            ):
                raise RuntimeError(f"scpp {args} returned {p.returncode}\n{p.stdout}")
            print("PASS scpp", *args, flush=True)
            return p.stdout

        run("new", "game")
        if packages:
            run("add", "glm")
            run("add", "vulkan")
            (project / "tests/packages.cpp").write_text("""import scpp.glm;
import scpp.vulkan;
int main() {
  return scpp::glm::length(3, 4, 0) == 5 &&
         scpp::vulkan::header_version == 275 &&
         scpp::vulkan::loader_version() != 0 ? 0 : 1;
}
""")

        run("build")
        if sys.platform == "win32":
            exe = project / ".scpp/build/windows-x64/src/main.exe"
            with exe.open("rb") as binary:
                if binary.read(2) != b"MZ":
                    raise RuntimeError("expected a native Windows executable")
        if "game | score 42" not in run("run"):
            raise RuntimeError("unexpected game output")
        run("test")
        run("check")
        run("fmt")
        run("doc")
        if "starting_score" not in (project / ".scpp/doc/index.html").read_text(encoding="utf-8"):
            raise RuntimeError("missing public function in reference")
        # A changed interface must invalidate its previous consumers.
        app = project / "src/app.cppm"
        app.write_text("export module app;\nexport int starting_score();\n")
        (project / "src/app.cpp").write_text("module app;\nint starting_score(){return 43;}\n")
        if "game | score 43" not in run("run"):
            raise RuntimeError("stale module or executable")
        run("test", fails_with="exited with 1")
        app.write_text("#include <vector>\nexport module app;\n")
        run("check", fails_with="preprocessor directives are disabled")
        app.write_text("export module app;\nimport other;\n")
        (project / "src/other.cppm").write_text("export module other;\nimport app;\n")
        run("check", fails_with="cyclic imports")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), "--packages" in sys.argv[2:])
