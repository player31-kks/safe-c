# scpp

A C++23 driver for the Safe C++ fork. The development build targets Linux x86-64,
including Ubuntu under WSL2. The scanner and compiler are built from this tree.
The pinned Safe C 0.5.27 SDK provides libc++, compiler-rt and LLD. Keep the SDK,
the checkout and the build tree together. The staged tools refer to all three.

## Build and test

From the repository root, use Bash, a C++ build environment, CMake, Ninja,
Python 3.10 or later, clang-format, curl and tar. Use a clean build directory.

```bash
set -eu
sdk="$PWD/../safe-c-sdk"
mkdir -p "$sdk"
curl -fL --retry 3 https://github.com/safe-c-project/safe-c/releases/download/safe-c-v0.5.27/safe-c-linux-x86_64.tar.gz -o "$sdk/compiler.tar.gz"
echo "3c2bf523c6207995a646b3e316665901d362f5b2acc1ef95239cf52f70f8d0cf  $sdk/compiler.tar.gz" | sha256sum -c -
tar xzf "$sdk/compiler.tar.gz" -C "$sdk" --strip-components=1
export PATH="$sdk/bin:$PATH"
cmake -S llvm -B ../build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_ASSERTIONS=ON \
  -DCMAKE_C_COMPILER="$sdk/bin/clang" -DCMAKE_CXX_COMPILER="$sdk/bin/clang++" \
  -DLLVM_ENABLE_PROJECTS=clang -DLLVM_TARGETS_TO_BUILD=X86 \
  -DCLANG_ENABLE_CIR=ON -DLLVM_USE_LINKER=lld -DLLVM_PARALLEL_LINK_JOBS=1 \
  -DSCPP_SAFE_C_SDK="$sdk"
ninja -C ../build -j6 check-scpp FileCheck split-file not llvm-config
../build/bin/llvm-lit -v clang/test/SemaCXX/safe-cxx-{requires-libcxx,import-std}.cpp
export PATH="$(realpath ../build/scpp/bin):$PATH"
```

For quicker local compiler iterations, configure both
`CMAKE_CXX_FLAGS_RELEASE` and `CMAKE_C_FLAGS_RELEASE` as `-O0 -DNDEBUG`.
Use `ninja -C ../build scpp-stage` to restage the tools after editing the CLI.
`check-scpp` also runs the offline module and driver tests. To test the downloads
and the system Vulkan loader, run
`python3 scpp/tests/cli.py ../build/scpp/bin/scpp --packages`.

## Try a project

```bash
scpp new game
cd game
scpp add glm
scpp add vulkan
scpp build
scpp run
scpp test
scpp check
scpp fmt
scpp doc
```

The example prints `game | score 42`. Its source lives in `src/`, with one
ordinary entry point in `src/main.cpp`, named interfaces in `.cppm` and
optional module implementations in `.cpp`. Each `tests/**/*.cpp` has its own
main. Clang supplies the P1689 import graph. User sources cannot use preprocessor
directives. Partitions and header units are outside the current CLI subset.
`check` checks sources, including tests, without linking. `doc` writes a local
HTML index with module imports and interface source at `.scpp/doc/index.html`.
Build products, package headers and per-project caches live under `.scpp/`.

`add` supports two reviewed adapters with exact versions in `scpp.json`.
The catalog pins SHA-256 checksums. It fetches headers from GitHub, and the
Vulkan adapter also needs the host's `libvulkan.so.1` (Vulkan 1.1 or later).
Add this as `tests/packages.cpp` to exercise both.

```cpp
import scpp.glm;
import scpp.vulkan;

int main() {
  auto length = scpp::glm::length(3, 4, 0);
  return length == 5 && scpp::vulkan::header_version == 275 &&
         scpp::vulkan::loader_version() != 0 ? 0 : 1;
}
```

These are narrow examples of trusted interop. The adapters use explicit
`__unsafe` functions to call the external libraries. Only the functions and
constant above are exposed. No arbitrary packages or GPU rendering are provided.

## Why import std works

A named module keeps preprocessor macros private. Checking for
`_LIBCPP_VERSION` again in every importer rejected declarations the BMI producer
had already validated. The checker now distinguishes imported declarations owned
by named modules from local system declarations. The producer still validates
its headers. Clang marks SafeCXX as a `NotCompatible` language option and rejects
plain BMIs in a checked translation unit. Use normal Clang module validation
and only load trusted build artifacts. No forced includes are needed.

The lit test covers incompatible producers, mixed headers, a macro visibility
check and two borrow errors. The integration test builds the actual libc++ BMI,
compares 18 cases with their single-file equivalents, checks a contract mismatch
and two relay cases, and requires an out-of-bounds vector access to trap.
A live scalar write through its original variable is currently allowed.
This suite does not establish full Rust equivalence.
