# Who uses Safe C and Safe C++

Projects outside this one that use Safe C or Safe C++, found by searching public code on GitHub. A listing isn't an
endorsement by the project. Are you using it, or want to be removed? [Tell us](https://github.com/safe-c-project/safe-c/issues/new).

## Libraries and programs

| Project | What it does with it |
|---|---|
| [safe-c-linux](https://github.com/ramosian-glider/safe-c-linux) (Linux kernel) | An independent port of Linux 7.4-rc5 that boots. It led to two patches sent to the kernel: an [out-of-bounds read](https://lore.kernel.org/all/20261220134402.1021531-1-glider@google.com/) that a bounds check caught at boot, and a [slow build step](https://lore.kernel.org/all/20261221154855.331776-1-glider@google.com/) |
| [tinyexr](https://github.com/syoyo/tinyexr) (OpenEXR image library) | The maintainer ported the library's sources to Safe C, along with the libraries it bundles |
| [markus](https://github.com/cristianadam/markus) (Markdown parser) | Ported to Safe C++ with no `__unsafe`; its 727 tests pass ([write-up](https://cristianadam.eu/20261217/porting-markus-to-safe-cpp/)) |
| [zlib](https://github.com/cristianadam/zlib/tree/safe-c) (compression, a fork) | An independent Safe C port |
| [bfetch](https://github.com/Mjoyufull/bfetch) (system info tool) | `bfetchsafe` is a port that builds with `safecc` |
| [aptx-adaptive-linux](https://github.com/AKS-LOGIC/aptx-adaptive-linux) (Bluetooth audio codec) | Runs `safecc` as a strict check next to its normal compiler |

## Toolchains and packages

| Project | What it does with it |
|---|---|
| [Elide toolchain](https://github.com/elide-dev/toolchain) | Ships Safe C as an add-on |
| [vaur](https://github.com/bflycomputer/vaur) (Arch Linux packages) | Packages `safe-c` and `safe-c-bin` |

Ports made by the Safe C project itself are on the [Evidence](guide.md#evidence) page.
