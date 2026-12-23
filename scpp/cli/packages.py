"""Versioned, header-only inputs for the two reviewed interop modules."""

from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import shutil
import tarfile
import urllib.request

CATALOG = {
    "glm": (
        "1.0.1",
        "g-truc/glm/tar.gz/refs/tags/1.0.1",
        "glm-1.0.1/",
        "9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c",
    ),
    "vulkan": (
        "1.3.275",
        "KhronosGroup/Vulkan-Headers/tar.gz/refs/tags/v1.3.275",
        "Vulkan-Headers-1.3.275/include/",
        "7161da645dbd33fd4ea61eec08e0d77389a640010acbf4afc00234f84df9b314",
    ),
}


def install(name, version):
    if name not in CATALOG or version != CATALOG[name][0]:
        raise ValueError(f"unsupported dependency: {name} {version}")
    _, url, prefix, digest = CATALOG[name]
    root = Path(".scpp/vendor") / f"{name}-{digest}"
    if root.is_dir():
        return root
    root.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=root.parent) as tmp:
        archive = Path(tmp) / "source.tar.gz"
        print(f"Fetching {name} {version}", flush=True)
        with urllib.request.urlopen("https://codeload.github.com/" + url, timeout=90) as source:
            with archive.open("wb") as dest:
                shutil.copyfileobj(source, dest)
        if sha256(archive.read_bytes()).hexdigest() != digest:
            raise ValueError(f"{name}: unexpected archive checksum")
        with tarfile.open(archive) as bundle:
            for item in bundle:
                if not item.isfile() or not item.name.startswith(prefix):
                    continue
                relative = Path(item.name.removeprefix(prefix))
                if relative.is_absolute() or ".." in relative.parts:
                    raise ValueError("invalid dependency path")
                if name == "glm" and relative.parts[0] != "glm":
                    continue
                path = Path(tmp) / "include" / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                with bundle.extractfile(item) as data, path.open("wb") as dest:
                    shutil.copyfileobj(data, dest)
        (Path(tmp) / "include").rename(root)
    return root


def save(project):
    # The manifest pins exact versions. SDK checksums live in CATALOG.
    temp = Path("scpp.json.tmp")
    temp.write_text(json.dumps(project, indent=2, sort_keys=True) + "\n")
    temp.replace("scpp.json")


def add(project, name):
    version = CATALOG[name][0]
    install(name, version)
    project["dependencies"][name] = version
    save(project)
    print(f"Added {name} {version}. Use import scpp.{name};")
