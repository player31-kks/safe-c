# P4415R0 adversarial cases

[P4415R0](https://wg21.link/p4415r0), the C++ Profiles implementation report, tests GCC's invalidation profile
against 19 adversarial dangling and use-after-free cases (Appendix A, A1 to A18 and F1). Each case here is the
paper's Compiler Explorer source, fetched from its short link, with the GCC profiles syntax removed
(`[[profiles::enforce(std::invalidation)]];` and `[[owner]]`) so it is plain ISO C++. The bug in each case is
unchanged. The header of each file gives the link and what was removed.

The last two columns are from the paper: GCC with the invalidation profile enforced, and Clang with profiles,
which accepts every case because it has no invalidation profile.

| Case | What it does | Our first error | Verdict | Refused for the bug | GCC profile | Clang profiles |
|---|---|---|---|---|---|---|
| [A01](A01.cpp) | `return &x` of a local | `stack memory associated with local variable 'x' is returned [-Werror,-Wlifetime-safety-return-stack-addr]` | refused at compile time | yes | rejected | accepted |
| [A02](A02.cpp) | `&x` escapes inside a returned `vector<int*>` | `returning a class that holds a reference, pointer, view or iterator is not allowed; the checker cannot follow a borrow inside a returned class [SCX0180]` | refused at compile time | yes | rejected | accepted |
| [A03](A03.cpp) | escapes inside a returned struct with a reference member | `stack memory associated with local variable 'x' is returned [-Werror,-Wlifetime-safety-return-stack-addr]` | refused at compile time | yes | rejected | accepted |
| [A04](A04.cpp) | escapes inside a returned lambda capturing by reference | `stack memory associated with local variable 'x' is returned [-Werror,-Wlifetime-safety-return-stack-addr]` | refused at compile time | yes | rejected | accepted |
| [A05](A05.cpp) | `int* p = &x; return p;` | `stack memory associated with local variable 'x' is returned [-Werror,-Wlifetime-safety-return-stack-addr]` | refused at compile time | yes | rejected | accepted |
| [A06](A06.cpp) | `delete p; *p = 9;` | `allocated object does not live long enough [-Werror,-Wlifetime-safety-use-after-free]` | refused at compile time | yes | rejected | accepted |
| [A07](A07.cpp) | conditional delete, then use | `allocated object does not live long enough [-Werror,-Wlifetime-safety-use-after-free]` | refused at compile time | yes | rejected | accepted |
| [A08](A08.cpp) | delete inside a callee, use after it returns | `'new' is not allowed; a raw owning pointer could be freed twice or used after it is freed [SCX0048]` | refused at compile time | no: refused because `new` is not allowed | rejected | accepted |
| [A09](A09.cpp) | double delete | `allocated object does not live long enough [-Werror,-Wlifetime-safety-use-after-free]` | refused at compile time | yes | rejected | accepted |
| [A10](A10.cpp) | owner never released (leak) | `'new' is not allowed; a raw owning pointer could be freed twice or used after it is freed [SCX0048]` | refused at compile time | no: refused because `new` is not allowed | rejected | accepted |
| [A11](A11.cpp) | A06 with no annotations | `allocated object does not live long enough [-Werror,-Wlifetime-safety-use-after-free]` | refused at compile time | yes | rejected | accepted |
| [A12](A12.cpp) | unique_ptr::get(), then reset(), then use | `the result of '*p' points into 'u', which a later call may move or free before the result of '*p' is used` | refused at compile time | yes | rejected | accepted |
| [A13](A13.cpp) | iterator into a vector grown in a callee | `'p' points into 'v', which a later call may move or free before 'p' is used` | refused at compile time | yes | rejected | accepted |
| [A14](A14.cpp) | raw pointer to v[0], vector grown in a callee | `the result of '*p' points into 'v', which a later call may move or free before the result of '*p' is used` | refused at compile time | yes | rejected | accepted |
| [A15](A15.cpp) | vector::data(), then push_back | `the result of '*p' points into 'v', which a later call may move or free before the result of '*p' is used` | refused at compile time | yes | rejected | accepted |
| [A16](A16.cpp) | string::data(), then append | `the result of '*p' points into 's', which a later call may move or free before the result of '*p' is used` | refused at compile time | yes | rejected | accepted |
| [A17](A17.cpp) | map reference held across insert | (none, it compiles) | accepted, not caught | no bug: `std::map::insert` keeps references valid | rejected | accepted |
| [A18](A18.cpp) | string::c_str(), then append, then read | `the result of '*p' points into 's', which a later call may move or free before the result of '*p' is used` | refused at compile time | yes | rejected | accepted |
| [F1](F1.cpp) | raw new returned from an unmarked function | `'new' is not allowed; a raw owning pointer could be freed twice or used after it is freed [SCX0048]` | refused at compile time | yes | rejected | accepted |

18 of 19 are refused at compile time, 16 of them by the rule about the bug. A08 and A10 are refused because
Safe C++ does not allow `new` at all, so the checker never reaches the use after free in A08 or the leak in A10.
A17 compiles and runs: `std::map::insert` does not invalidate references to existing elements, so the reference
is still valid when it is written. Built with `-fsafe-cxx` it exits 0, and built with AddressSanitizer it runs
clean. Erasing the element or clearing the map in place of the insert is refused.

## Running it

```
CXX=build.noindex/bin/clang++ bash clang/utils/safe-cxx/p4415/run.sh
```

It compiles each case with `-fsafe-cxx -std=c++20 -fsyntax-only` and compares the result with
[expected.txt](expected.txt): the first error message, or `accepted`. It fails on any change and prints
`p4415: N of 19 refused`. It runs as the `p4415` gate of `clang/utils/safe-c/check-all.sh`.
