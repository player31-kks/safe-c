# Adopting Safe C++

> This page is for C++. For C see [Adopting Safe C](adoption.md).

[Back to the README](../README.md)

| | |
|---|---|
| Opt a file in | build it with `safec++` (`clang++ -fsafe-cxx`) |
| Check only, keep your compiler | `safec++ -fsyntax-only file.cpp` in CI |
| Opt out a block or function | `__unsafe { }`, or `__unsafe` on the function |
| Opt out a header not ported yet | mark its functions `__unsafe`, or call it only from files built without `-fsafe-cxx` |
| Build with GCC, MSVC or stock Clang | `#include <safe/config.hpp>` ([safe-cxx-std](../safe-cxx-std)) in files that use `__unsafe` or `__bounds_proven`: other compilers then see nothing there |
| Link with other files | same ABI, when both sides use the same libc++ settings ([details](safe-cxx.md#abi)) |
| Decide you don't like it | drop the flag; the file is standard C++, and other compilers ignore the attributes |

Run-time bounds checks come from hardened libc++, so build with libc++. Google runs hardened libc++ across its
production servers at an average 0.30% cost ([Google Security Blog](https://security.googleblog.com/2024/11/retrofitting-spatial-safety-to-hundreds.html)).

## Most common rewrites

Most of a port is replacing a raw pointer with something that knows its size or its owner. In the re2, leveldb and
yaml-cpp ports, these show up most, in order:

| Rewrite | Before | After |
|---|---|---|
| An index instead of a pointer that walks a buffer | `for (const char *p = s.data(); p != s.data() + s.size(); ++p)` | `for (size_t i = 0; i < s.size(); ++i)`, then `s[i]` |
| `std::span` instead of a pointer and a length | `int sum(const int *p, size_t n)` | `int sum(std::span<const int> v)` |
| `std::string_view` instead of `const char *` and a length | `bool starts(const char *s, size_t n, const char *prefix, size_t m)` | `bool starts(std::string_view s, std::string_view prefix)` |
| `std::vector` or `std::array` instead of a C array or `new T[n]` | `int buf[16];` then `buf[i]`, `new int[n]` | `std::array<int, 16> buf;`, `std::vector<int>(n)` |
| `std::unique_ptr` instead of `new` and `delete` | `Node *make() { return new Node; }` | `std::unique_ptr<Node> make() { return std::make_unique<Node>(); }` |
| `std::optional` instead of a null pointer meaning "no value" | `const Entry *find(int key)` | `std::optional<Entry> find(int key)` |

Safe C++ refuses the before column where it indexes or walks a raw pointer, or calls `new`, with errors like "pointer
arithmetic is not allowed in Safe C++; use std::span, a container or an index" and "'new' is not allowed in Safe C++;
use std::make_unique, std::make_shared or a container". The last row is the exception: a pointer you check for null
first is accepted, and the ports moved to `std::optional` because it puts "maybe no value" in the type.

An index is also how objects point at each other: a field `uint32_t parent` (a position in a vector) instead of
`Node *parent`, which can't dangle when the vector grows.

## Lifetimes

Most lifetimes are never written, like Rust's elided ones: a function's result borrows from its
parameters, and a method's from its object.

```cpp
std::string_view first_word(const std::string& s);

std::string_view w = first_word(std::string("hello world"));
// error: temporary object does not live long enough
```

**Structs that hold references.** Most of the time you don't write lifetimes. If a function takes a
`std::string` and returns a `std::string_view`, the compiler assumes the view points into that string.

That breaks down when a struct holds views. Here `Entry` holds two `string_view`s, and `make` fills them from
two different strings. Nothing in plain C++ says which string each view points into, so the compiler can't
tell when one of them dangles. You write it down:

```cpp
// Entry holds two views, and each one can point into a different object.
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
};

// k points into a, v points into b.
[[clang::lifetimes(key = a, val = b)]]
Entry make(const std::string& a, const std::string& b);
```

Now the compiler tracks each view on its own:

```cpp
std::string_view g(const std::string& name) {
  Entry e;
  {
    std::string value = "42";
    e = make(name, value);
  }             // value is destroyed here
  return e.k;   // fine: k points into name
  return e.v;   // error: v pointed into value
}
```

It's the same idea as `struct Entry<'key, 'val>` in Rust. The compiler also checks that the body of `make`
really matches its annotation.

**Calling a method uses the whole object.** Below, `b` changes, so `v` may dangle while `k` is still fine:

```cpp
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  size_t key_size() const { return k.size(); }
  [[clang::lifetimes(return = key)]] std::string_view key() const { return k; }
};

size_t f1(std::string& a, std::string& b) {
  Entry e = make(a, b);   // k points into a, v points into b
  b += "x";               // may move b's buffer, so v may dangle
  return e.k.size();      // fine: reading k only needs a
}

size_t f2(std::string& a, std::string& b) {
  Entry e = make(a, b);
  b += "x";
  return e.key_size();    // error: a method call uses all of e, including v
}

size_t g(std::string& a, std::string& b) {
  Entry e = make(a, b);
  std::string_view k = e.key();  // key() returns only the 'key' lifetime: k points into a
  b += "x";
  return k.size();               // fine
}
```

To call a method after one source changes, get what you need first, like `g` does. Rust refuses `f1` too.
[Try it in the playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.pVPRjpswEHz3V4zupIaoKFH7COXe-hWnKDKwEMvGPtmGKz3l3ytj0uMIlaqWJ2s9np2dWR6FrlRfE745b4Vun9jjqnIeBL0-MXY84rv2dsTFqNrBvxqEG5eC6xrEqwuMJlRc48UI7SG0N-CoRdOQJe0R-Q7MedtXHs_PleK6zTIlGvKio_MLt7xziaQxxcDV_nSaW74x3MMDLkCcr7NsoRUy34TPjHfwIcCd-ElnD0njORyTPSqjnccbLPneashDrOe4brG7ZMYV-KMsGjdoA981n-yV0Tg3O5di-FAoD2yjraQRxQTmCgXK_enEomkdl5TEdgstnwJ2o1ruc8ZmF5ovyfrFCjslEtsQitiKp4EEwF-MwoASnws8_HgIL5bf8YiOj-jMQCh3DmUf9ieFMximm5rrVhHDzUI6vGdzY2iEpgyWeC10Cwmj1QhNVDtwdn0f9Ou_D7oc4YOY3yuUz2LIWmMzcHTkL6ZGxZVC78ghHEwDShF_uiB2WOhr_0ve_QaiiAInbSGmaSWjdBdN8hfCTtK4w23HsnWa25OvQljmGdJgV_YL).

If your class only holds one view, `[[gsl::Pointer]]` is enough. `std::vector`, `std::optional`,
`std::array`, `std::deque` and `std::span` of these classes are checked too. Not supported yet: maps and
sets of views, containers of containers of views, and saying one lifetime outlives another.

## Libraries you don't control

A third-party library's headers don't say which of its classes own memory and which only point into it, so code that
uses them is refused. PyTorch's `c10::IntArrayRef` is a view like `std::span`, but without telling the compiler,
`numel(v)` with a `std::vector` fails with "a temporary of a class that holds a borrow is not allowed".

You don't have to change the library. Put an `APINotes.apinotes` file in the directory of its header:

```yaml
# c10/util/APINotes.apinotes
Name: c10
Namespaces:
  - Name: c10
    Tags:
      - Name: ArrayRef
        SafeCXXKind: view     # like [[gsl::Pointer]]; use owner for a container, like [[gsl::Owner]]
```

Include the library as a system header (`-isystem`) and add `-fapinotes`. Now code that uses it is checked like code
that uses `std::span` and `std::vector`:

```cpp
std::vector<int64_t> v{2, 3};
numel(v);                 // ok
c10::IntArrayRef r(v);
v.push_back(4);
numel(r);                 // error: 'r' points into 'v', which a later call may move or free before 'r' is used
```

The library's own code is trusted, like the standard library: this checks your code, not the library's. A view
class's methods are trusted as written, so mark a class `view` or `owner` only if it really behaves like
`std::span` or `std::vector`.
