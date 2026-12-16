# safe-cxx-std

Pointer-free wrappers for the POSIX calls checked code needs (`safe::unique_fd`, `safe::send`/`recv`,
`safe::address`, `safe::resolve`, `safe::parse<T>`, `safe::guarded<T>`, `safe::synchronized<T>`, `safe::join`, `safe::generator<T>`), in namespace `safe`.
Plain C++17: any compiler builds them; under `safec++` they are also checked at every call site.

## Getting the headers

- **With `safec++`:** nothing to do. The release packages ship them and `safec++` puts them on the
  include path. `#include <safe/fd.hpp>` works.
- **With any other compiler** (a build that does not use `safec++`): download
  `safe-cxx-std-headers.tar.gz` from a [release](https://github.com/safe-c-project/safe-c/releases)
  and add its directory with `-I`.
- **CMake:**

  ```cmake
  include(FetchContent)
  FetchContent_Declare(safe_cxx_std
    URL https://github.com/safe-c-project/safe-c/releases/download/safe-c-v0.5.3/safe-cxx-std-headers.tar.gz)
  FetchContent_MakeAvailable(safe_cxx_std)
  target_include_directories(app PRIVATE ${safe_cxx_std_SOURCE_DIR})
  ```

The same source then builds with g++, MSVC or plain clang++ (unchecked) and with `safec++` (checked).
POSIX only for now: `fd.hpp`, `address.hpp`, `net.hpp` need a POSIX system.
