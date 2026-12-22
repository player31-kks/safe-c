# Safe C++ in detail

[Back to the memory safety rules](memory-safety.md)

## How callers are checked

A callee may assume that a mutable borrow it is given doesn't overlap any of its other arguments. Every caller is
checked so that this holds:

1. Every borrow records what it may point into: `s`, some element of `v`, the children of some element of `n.kids`.
2. At a call, the arguments are compared in pairs. If the compiler can't tell whether two of them point into the
   same memory, it assumes they do.
3. If an argument the callee can write through may overlap another argument, the call is refused (SCX0001). Only
   the signature counts: the body may be in another file, behind a virtual call, or changed later.
4. The library calls your functions too, like `std::equal` calling `compare`. Those calls aren't in your code, so
   a function with mutable reference parameters can't be handed to a library function that may pass it the same object
   twice (SCX0031).
5. Any way a borrow could reach a function without going through a checked call is refused: a borrow kept in a
   class field, a mutable global, a write through `shared_ptr`, or a call through a function pointer that passes a
   borrow.

So two mutable borrows of the same memory can't reach one function: every path goes through a check or doesn't
compile. [Proof](memory-safety.md#proof) shows the rules are sound across calls at any depth.

## Views that overlap inside a container

**One argument aliases itself.** `walk` gets one argument, so no check between arguments sees `reserve` free the buffer `views[1]` points into. Safe C++ refuses the overlap where the second view enters the container.

```cpp
struct Node { std::vector<Node> children; int value = 42; };

void walk(std::span<std::span<Node>> views) {
  views[0][0].children.reserve(100);  // may free what views[1] points into
  std::printf("%d\n", views[1][0].value);  // use after free
}

std::vector<Node> roots(1);
roots[0].children.resize(1);
std::vector<std::span<Node>> views;
views.push_back(std::span<Node>(roots));
views.push_back(std::span<Node>(roots[0].children));
walk(views);
```

```text
example.cpp:18:19: error: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
   18 |   views.push_back(std::span<Node>(roots[0].children));
      |                   ^
example.cpp:18:19: note: keep views that overlap in separate containers
example.cpp:18:19: note: or store indices
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.jVHLbsIwELz7K0agSomEklD1RGg-of0AiioTb4rVxI78CKKIf69iA41aDvVp7Z2dmR3PpapbLwjr2johdcXmtxfbczW9D1Q7bSrGrDO-dnjRgnCCdWK1ir31-FSh3stWGFIlpHIYeOsJz3h6LHEuGctzvCoCNx--I-UW2HmHQdLBbpZb9FoqZ8dBjY46bY6XXrFFzRUaQ5SxQUuBA28_k6A-Ol3_VMFFFedSnBhuFJtim13dZYYsmYGSZVGkJa4nz9HxY9CB2xN2vmnI3DXIEJfvjVSuSWYP4k3NFjfoKDaMy0f2PIe3BN44MoGenRkbA-q4VEn0-TdLo7WzyTItGWL9ewX5RZf2dPh-GCMqFFnv7f59x-tpgAGZBJE0EP4LOvUTx8K_xPBLdmbf)

**Accepted: one argument, overlapping read-only views.** The views overlap, but nothing writes through them, so nothing frees.

```cpp
int sum(std::span<const std::span<const Node>> views) {
  int total = 0;
  for (std::span<const Node> v : views)
    for (const Node &n : v) total += n.value;
  return total;
}

std::vector<std::span<const Node>> views;
views.push_back(std::span<const Node>(roots));
views.push_back(std::span<const Node>(roots[0].children));
sum(views);
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.lVHBTsMwDL3nK542gVoxuoE4tVs_gQNXQChrXRrRJVXidhrT_h0l7cbEEBI3289-fs-eKl00XUlYFo5LZXIxPVVcK_V53lPBxuZCOLZdwXg0JWEPx2WaDtjSl3IUtWpKSzqD0oxeNh1hhYf7DIdMiPkcTyTLW6ObHXpFW4eN3MH0ZBvZptCGa6XfsbWKyc3gzKlUWSKXCM_quk0UNnuVy8Jox_iZBzX5sCPGXiDoYcOywQqLTACVsbjgGVz0SMdRAYyd3ziutcfjke5mBZ0Ep57VEndWD1AmDiIo3kilo0HG5cmsMeyiuzhM-_h58Zoc75hYcuqTRvh8-C_HvjcESdu5-m0ti4_fnUZhYRzI5_PjIxy4JlTKOg40M6w7hj1-7n_k526GRaG5tUpzFU2uyhc9mYWfDheP_dW-AA)

## Functions the library calls

**A callback that writes.** `std::equal` may hand `cmp` the same element as both arguments, so `a[0] = b[0]` would write through one view while it reads the other.

```cpp
bool cmp(std::span<int> a, std::span<int> b) {
  a[0] = b[0];
  return true;
}

std::equal(vs.begin(), vs.end(), vs.begin(), vs.end(), cmp);
```

```text
example.cpp:16:65: error: std::equal may call 'cmp' with the same element as both arguments, and 'cmp' takes mutable views; two mutable views of one element are not allowed [SCX0031]
   16 |   return std::equal(vs.begin(), vs.end(), vs.begin(), vs.end(), cmp);
      |                                                                 ^
example.cpp:6:6: note: make cmp's parameters read-only: bool cmp(std::span<const int> a, std::span<const int> b)
    6 | bool cmp(std::span<int> a, std::span<int> b) {
      |      ^
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.bVDLboMwELz7K0bKBSQEaY9A-REUVcasghVsUz9Iqij_Xm2omrTqbXdmZ2d2d9qqOY2EVs5H53WcTCd2P2BYpH3uV1LR-U6IqkKIY13TR5IzjPzEJO0IZRbEiRCkIbAY8awVlWJwbmY2u6uYabWNHWSBP8iQ4yoA2e8PeMPQ7w-NADzF5C2iT9SImxDaRhipbbZNc3vpWXB9KfB6Y8l97xa4_e3RYQ08sYZySWF6H6Q6ZZecoaoCee98vZ0iTxRgUpTDTFg1nUODFOgps3I2RPbvHikfn8nWUA505JwF25Edv6t_UGWWnI_7Ag)

A lambda or function passed to an algorithm, and operators like `<`, `==` and `=`, follow one contract:
- its reference and view parameters may be the same object;
- where the library stores its result back over an argument (`std::transform` in place, `std::accumulate`), the
  result can't borrow from the arguments;
- a `mutable` one doesn't keep a view or iterator from one call to the next.

## Writing lifetimes yourself

When a body is in another file, or a class holds borrows that die at different times, use these annotations:

| Annotation | Says | Needed when |
|---|---|---|
| `[[clang::lifetimebound]]` on a parameter: `std::string_view first(const std::string &s [[clang::lifetimebound]]);` | the result borrows from this parameter | a declaration with no body returns a borrow of only some of its arguments |
| `[[clang::lifetime_params(key, val)]]` on a class, `[[clang::lifetime(key)]]` on each field | the class holds borrows with these lifetimes, and which one each field has | a class holds a borrow; each field is then tracked on its own |
| `[[clang::lifetimes(key = a, val = b)]]` on a function | which argument fills which lifetime of the result | a declaration with no body returns a class with lifetime parameters |
| `[[clang::lifetime_capture_by(out)]]` on a parameter | the parameter is stored in `out`, so it must outlive `out` | a function stores a borrow into a container of views it is passed |

**Lifetimes per field.** Each field carries its own lifetime, so returning `e.v` (from the caller's `name`) is fine and returning `e.k` (from the local `key`) is refused.

```cpp
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  Entry() = default;
  Entry(std::string_view k, std::string_view v) : k(k), v(v) {}
};

[[clang::lifetimes(key = a, val = b)]]
Entry make(const std::string &a, const std::string &b);

std::string_view value_of(const std::string &name) {
  std::string key = std::string("k:") + name;
  Entry e = make(key, name);
  return e.v;   // ok: v borrows from name, which the caller owns
}

std::string_view key_of(const std::string &name) {
  std::string key = std::string("k:") + name;
  Entry e = make(key, name);
  return e.k;   // error: k borrows from the local key
}
```

```text
example.cpp:23:18: error: stack memory associated with local variable 'key' is returned [SCX0215]
   23 |   Entry e = make(key, name);
      |                  ^~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.xZFBasMwFET3OsXQQLGoafZyk11PEUxQ5O_ESJaKJNuE4LsXOSF1a--7HT3mz4w2jVWmqwgfKsSqcXu2eSoh-sael8qxb2jYMxai71TE4aCMtGchTFNTbFo6fkkv25BpuubopeFliU8b_RU3hiWeuISEWAkxuwBdrOIPxwXeJ3y6k3HsUFEtOxN_xKV_vmLCIaAzzXP0Wc9xG9lYMLZIMbXDDnJqiB1OvCzZvWUrNWXK2RDn_niVOVbUEy_SlH9zSNPR0dVrPla2xKct5_I9z0zJXrR44XhD4p8zgLC7J5y-xyav9Ogpdt6C3vsCwHYLpwV6nJz3bgiovWsnOMdwadQF8UJQ0hjycIMNbFwpoen6LxX0owJ577yA_t0iJTdOSZPusZF9Aw)

**A parameter stored in another.** The annotation marks `s` as stored in `out`, so every call is checked to store only what outlives the vector.

```cpp
void keep(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}

std::string kept = std::string("kept name");
std::vector<std::string_view> names;
keep(names, kept);    // ok: kept outlives names
{
  std::string tmp = std::string("temporary name");
  keep(names, tmp);   // error: names outlives tmp
}
std::printf("%zu\n", names.size());
```

```text
example.cpp:18:17: error: local variable 'tmp' does not live long enough [SCX0215]
   18 |     keep(names, tmp);                 // error: names outlives tmp
      |                 ^~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.dVDbbsIwDH3PV1hFm1Kpou-F8SMMVaE1LGpzUex0gol_n5oOKGzzS-Kjo3PxQtumjy3CuiFutduIxQ0hDtoefyP1oPFzDg_YsAsbIcoSCDQBsQvYgrbgIhdADghMJB7XXg84vksxON1Ch-glcVtVk8o6_edG8DqKCLjNMwMIttumV_ZYVb0-IGuDdaM8x4D1_iRd5Hy3y-FLQDL2kT7qvWo6SflKXITQlsEobeXEmelDh57hbQ7JLGFWGczy1ZX-b3irDNJIS0XTViTVfHVvdJ2yBNdVk-nPqWhSEJCiPYZj45-zMRrvggqnWcBHbzb-D-uyBAzBhWqyu7uz8QLgcu3pg7Z8kNnLOb7brJjYS9JnlHk65jc)

## Irregular library APIs

The standard library doesn't follow a single convention. Some iterator pairs must come from one container, a returned
reference is tied to only some arguments, and `map::insert(hint, value)` needs a hint from that same map. Safe C++
handles each kind without annotations in your code. Which standard library calls may free or move memory is built into
the compiler, as Rust's standard library marks it with `&mut self`. Facts about other libraries' types, such as which
are views, may cross threads, or which methods may free or move elements (the `SafeCXXEffect` key:
`reads`, `keeps-elements`, `invalidates`), go in an [API notes](https://clang.llvm.org/docs/APINotes.html) file next to the
library's headers, written once per library.

| Code | Safe C++ | How |
|---|---|---|
| `std::find(a.begin(), b.end(), x)` | refused | the ends of a range must come from one container, checked at the call |
| `std::all_of(a.begin(), a.end(), p)` | accepted | |
| `int &r = m.at(std::string("k"));` | accepted | the result is tied to `m` only, worked out from the body |
| `const int &r = std::max(a, 2);` | refused | the result may point into the temporary `2` |
| `m.insert(n.begin(), {1, 2})` | refused | the hint must come from `m` |
| `auto it = m.find(k);` | refused | map iterators are not bounds checked; use `at()`, `contains()` or a range-for loop |
| `f(vec[0], vec[1])` with `const int &` parameters | accepted | the mutable `operator[]` is chosen, but it doesn't free anything, and both parameters are `const` |

## What this relies on

These rules hold because Safe C++ is a subset of C++. Each construct below is refused because it would let a borrow
hide from the analysis, or break an assumption the rules rely on:

- **`const_cast` and `mutable`.** Rule 2 lets two `const` arguments overlap, and a `const` method call never ends a
  borrow. Both need `const` to mean nothing is written.
- **Unions, `reinterpret_cast` and C casts.** They let the same bytes be read as another type, such as an integer as a
  pointer, which no borrow tracking can follow. So C++'s strict aliasing rule never comes up.
- **Code compiled without `-fsafe-cxx`.** A call is checked against the callee's signature, so the callee's body
  must be checked too: every function a safe file calls is defined in a safe file, is in the standard library table,
  or is `__unsafe` with its lifetimes written out. Rust has the same assumption: code outside the checker is
  `unsafe`.
- **Hand-written copy and move assignment.** The standard library may assign an object to itself, and an operator
  that frees before it copies then reads freed memory. `= default` is always correct.

Bounds checks come from hardened libc++, and the [thread rules](safe-cxx-rules.md#threads) rule out data
races. The full list is in [Safe C++ rules](safe-cxx-rules.md).

