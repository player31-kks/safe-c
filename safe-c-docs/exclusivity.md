# How Safe C/C++ achieves temporal and spatial memory safety

_How Safe C and Safe C++ prevent use after free and out-of-bounds access, compared with Rust._

- [Temporal safety](#temporal-safety)
  - [Safe C++](#cxx-temporal-safety)
    - [1. All memory access is explicit and analyzable](#1-all-memory-access-is-explicit-and-analyzable)
    - [2. Borrows that meet at a call don't overlap](#2-borrows-that-meet-at-a-call-dont-overlap)
    - [3. Borrows are invalidated when their memory may be freed or moved](#3-borrows-are-invalidated-when-their-memory-may-be-freed-or-moved)
    - [4. Borrows carry the lifetimes of what they borrow from](#4-borrows-carry-the-lifetimes-of-what-they-borrow-from)
    - [Compared with Rust](#compared-with-rust)
    - [Without a new reference type](#without-a-new-reference-type)
    - [Irregular library APIs](#irregular-library-apis)
    - [What this relies on](#what-this-relies-on)
    - [Proof](#proof)
  - [Safe C](#c-temporal-safety)
- [Spatial safety](#spatial-safety)
  - [Safe C++](#cxx-spatial-safety)
  - [Safe C](#c-spatial-safety)
- [Other languages that work this way](#other-languages-that-work-this-way)
- [What is checked at compile time and at run time](#what-is-checked-at-compile-time-and-at-run-time)

## Temporal safety

Temporal safety means memory is never used after it is freed or moved. Safe C/C++ checks it entirely at compile time.

<a id="cxx-temporal-safety"></a>

### Safe C++

Ownership is ordinary C++. Every heap object has one owner (`std::unique_ptr`, `std::vector`, `std::string`, or a
struct holding them) that frees it in its destructor. Raw owning pointers, `delete` and use after `std::move` are
refused. Every other pointer, reference, iterator or view is a borrow, and a borrow checker enforces four rules that make every borrow safe:

1. **All memory access is explicit and analyzable.** A function reaches memory only through its arguments and through
   globals that are never freed or moved: constants, `std::atomic` numbers and `thread_local` numbers.
2. **Borrows that meet at a call don't overlap.** Two borrows handed to the same function, constructor, container or lambda
   can't overlap when one of them can write. Every caller is checked, so the callee never has to check for overlap.
3. **Borrows are invalidated when their memory may be freed or moved.** Dataflow analysis in each function invalidates
   every borrow of memory that a call may free or move. `push_back` invalidates every reference into the vector.
4. **Borrows carry the lifetimes of what they borrow from.** The result of
   `std::string_view first_word(const std::string &s)` can't outlive `s`. A struct holding views is a borrow too:
   `Entry e(a, b)` can't outlive `a` or `b`.

Each rule below shows Safe C++ with the compiler's real output, with the Rust program folded under it. Every example
opens in the [Safe C++ playground](https://safe-c-project.github.io/playground/) or the
[Rust Playground](https://play.rust-lang.org).

#### 1. All memory access is explicit and analyzable

A function reaches memory only through its arguments and its own locals, so the checker sees every borrow it uses. The other ways to reach memory are refused.

<!-- example: 1 -->
**Mutable global.** Any function can call `add` and reallocate `names` while its caller holds a reference into it.

```cpp
std::vector<std::string> names;
std::atomic<int> hits;   // ok

void add(const std::string &n) {
  names.push_back(n);
  hits.fetch_add(1);
}
```

```text
example.cpp:5:26: error: 'names' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
    5 | std::vector<std::string> names;  // error: any function could reallocate it
      |                          ^
example.cpp:5:26: note: pass it as a parameter
example.cpp:5:26: note: or make it const
example.cpp:5:26: note: or, for a number, bool or enum shared across threads, use std::atomic<T>
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.TY7BasNADETv-xVDAsWGEtOrbfIrQdmV4yW2tmhll1L678XeEqyTNNKb0TmKn5bA6MnSHP3VnV9KNo3yOCore0t6dS5baNsy9Xv_fwuhmXMHNA1YNWkLkm8Mi3iLSeDTMgUo0zQlT8aIVrxKeh_FrhijbRavahqkZwvCl0Zj-JHkwRkEWeY76zuEV1YMypydW1MMoBAqnyQbDt_hTWr8OJQnL59LHm938s9K6s5hj70MbH68bfhH3blf56IYZopSFXTbHCyrE53qnVa2RaWYTIlCteN_)

<details><summary>Rust equivalent</summary>

```rust
static mut NAMES: Vec<String> = Vec::new();

fn add(n: &str) {
    NAMES.push(n.to_string());
}
// error[E0133]: use of mutable static
// is unsafe
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=use%20std%3A%3Async%3A%3Aatomic%3A%3A%7BAtomicI32%2C%20Ordering%7D%3B%0A%0Astatic%20mut%20NAMES%3A%20Vec%3CString%3E%20%3D%20Vec%3A%3Anew%28%29%3B%0Astatic%20HITS%3A%20AtomicI32%20%3D%20AtomicI32%3A%3Anew%280%29%3B%0A%0Afn%20add%28n%3A%20%26str%29%20%7B%0A%20%20%20%20NAMES.push%28n.to_string%28%29%29%3B%20%2F%2F%20error%3A%20use%20of%20mutable%20static%20is%20unsafe%0A%20%20%20%20HITS.fetch_add%281%2C%20Ordering%3A%3ARelaxed%29%3B%0A%7D%0A%0Afn%20main%28%29%20%7B%0A%20%20%20%20add%28%22a%22%29%3B%0A%20%20%20%20println%21%28%22%7B%7D%22%2C%20HITS.load%28Ordering%3A%3ARelaxed%29%29%3B%0A%7D%0A)

</details>

<!-- cpp-example: 1b -->
**Pointer field.** `last` can outlive the string it points to, and nothing at a later `*last` shows it.

```cpp
struct Cache { const std::string *last = nullptr; };
```

```text
example.cpp:3:35: error: field 'last' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
    3 | struct Cache { const std::string *last = nullptr; };
      |                                   ^
example.cpp:3:35: note: keep the borrow as a reference: declare 'last' as [[clang::lifetime(src)]] const std::string &, mark 'Cache' [[clang::lifetime_params(src)]], and give it a constructor that takes what it borrows
example.cpp:3:35: note: or store an owning type: std::string, std::vector, std::unique_ptr
example.cpp:3:35: note: or store an index into the container it points into
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.JcoxDoMwEATA_l6xEg2horYhDS-xbCuxZC7R3bpC_D1Fpp6pae6jVGxOa_p6ijhtZOJI-V1xIX_UCWcJ4V-w9OTEDh29f2kRdxRpSpyp6fzABascplgjbvkB)

- Mutable globals and statics are refused, except `std::atomic` numbers, bools and enums.
- A class whose fields borrow declares them with `[[clang::lifetime_params]]` and `[[clang::lifetime]]` (rule 4). The
  object is then tracked as a borrow, like a Rust struct with a lifetime parameter.
- An object shared through `std::shared_ptr` can't be changed (use `std::shared_ptr<const T>`). Rust needs
  `Rc<RefCell<T>>` for that.
- A thread gets only what it owns, or one mutable borrow each through `safe::join`.

<!-- cpp-ok: 1ok -->
**Accepted: an atomic counter and a const global.** Neither global can free memory a caller is borrowing.

```cpp
// ok: a write changes the number, never frees memory
std::atomic<int> hits;
// ok: a const global never changes
const std::string greeting = "hello";

int visit() {
  hits.fetch_add(1);
  return static_cast<int>(greeting.size());
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.Rc7BbsIwDAbgu5_iF1xaaQJxbVlfBYXUNNZSR0pc0Dbt3RFttt0s2_9n70V9XEbG2VmaxQ-0_-sUy6LTQHQ8In10cHhkMYYPTicusMDQZb5yfoPynTNumblg5jnlTyo2dt2mnkVtQBAr_T_mkxbDFNPVxZqvMm2jFdiewJSZ7VW8Yxc4xrTriUQNdyliTYtvwnrgcGPz4eLGsTm1PQGZbcmKYs7EX7wrtn7T_IqHIl_ctG1PP5s4O9EK1my98dp4Ag)

#### 2. Borrows that meet at a call don't overlap

Aliasing is when one piece of memory can be reached two ways, like `int &r = v[0];`. It becomes a bug once one
way frees or moves the memory: `v.push_back(3)` may reallocate, and then `r` points at freed memory.

Rust prevents it with the law of exclusivity: while a `&mut` borrow exists, nothing else may use that memory.
Safe C++ doesn't apply that law everywhere. Inside a function, mutable borrows may coexist as in ordinary C++, and
rule 3 ends a borrow where its memory may be freed or moved. Exclusivity is enforced where a function can't see what
its caller holds: two borrows handed to the same function, constructor, container or lambda can't overlap if either
is mutable. A reference, pointer, iterator or view is mutable unless it is `const` all the way down, so a function
that only reads should take `const`.

<!-- example: 2 -->
**Two arguments alias.** `out` and `in` are the same string, so `push_back` may move the buffer the loop is reading: a use after free.

```cpp
void copy_into(std::string &out, const std::string &in) {
  for (char c : in) out.push_back(c);
}

std::string s = std::string("abc");
copy_into(s, s);
```

```text
example.cpp:7:16: error: 's' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 's' refers to [SCX0001]
    7 |   copy_into(s, s);
      |                ^
example.cpp:7:16: note: pass the object once
example.cpp:7:16: note: or copy what the call needs into a local first
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.Vc7BCsIwEATQ-37FUEESKOK5VX-lpJtqg7opyUaQ0n8X9dIe5w0MswvCj-IHnLKmILcL0SsGD47Tuwui0WT1TfMvsY9Fa3CUrNh4EIsZ15hgeHQJjAZfi0UPU8lj1zu-G7YtFqIgiqcLYixmwmYo47zOpnI9V7YlrA_VyD9Kg5YkOLa00Ac)

<details><summary>Rust equivalent</summary>

```rust
fn copy_into(out: &mut String, inp: &str) { ... }

copy_into(&mut s, &s);
// error[E0502]: cannot borrow `s` as immutable
// because it is also borrowed as mutable
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20copy_into%28out%3A%20%26mut%20String%2C%20inp%3A%20%26str%29%20%7B%20for%20c%20in%20inp.chars%28%29%20%7B%20out.push%28c%29%3B%20%7D%20%7D%0A%0Afn%20main%28%29%20%7B%0A%20%20%20%20let%20mut%20s%20%3D%20String%3A%3Afrom%28%22abc%22%29%3B%0A%20%20%20%20copy_into%28%26mut%20s%2C%20%26s%29%3B%0A%20%20%20%20println%21%28%22%7B%7D%22%2C%20s%29%3B%0A%7D%0A)

</details>

Each function is checked on its own. Inside `copy_into`, `out` and `in` are taken to be separate, so it may grow `out`
while it reads `in`. Every call is checked for that. At a call, Safe C++ gives the same answers as Rust:

| Code | Safe C++ | Rust |
|---|---|---|
| `g(x, x)`: two mutable references to one `int` | error | error |
| `h(x, x)`: a const and a mutable reference to one `int` | error | error |
| `c(x, x)`: two const references | ok | ok |
| `k(s, s.a)`: the whole struct, and one of its fields as mutable | error | error |
| `g(s.a, s.b)`: two different fields | ok | ok |
| `g(v[0], v[1])`: two elements of one array or `std::vector` | error | error |
| `int &r = v[0]; v[1] = 7; r = 5;`: not a call | ok | error |

<!-- cpp-example: 2b -->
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

##### Mutability

<!-- example: 2d -->
**Read-only, but not const.** `same(s, s)` is refused even though the body only reads, because its parameters aren't `const` (see [how callers are checked](#how-callers-are-checked)). The first note names the fix.

```cpp
bool same(std::string &a, std::string &b) {
  return a == b;
}

std::string s = std::string("abc");
same(s, s);
```

```text
example.cpp:9:31: error: 's' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 's' refers to [SCX0001]
    9 |   std::printf("%d\n", same(s, s));
      |                               ^
example.cpp:5:6: note: make 'a' and 'b' const: bool same(const std::string &a, const std::string &b)
example.cpp:9:31: note: pass the object once
example.cpp:9:31: note: or copy what the call needs into a local first
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.VY7NCoMwEITveYpBaYkg9W6rr9AX6CUxaQ1oIslKkeK7d0t_qKdhZmc_Jne-G2ZjceoSGRdakf-SRNH5WytEVeHshwXRKpOgA_Ul9Eyg3mJSUY2WbExIaoEjjCz36MgehA5h4Hi0kuF1_QZir0psvC7wYDjN0UOhaaCPWIVw_gVzXvJZYPOS0Px7mSndZcXx25o4pKvMdubis_KzgLXgyiqe)

<details><summary>Rust equivalent</summary>

```rust
fn same(a: &mut String, b: &mut String) -> bool { a == b }

same(&mut s, &mut s);
// error[E0499]: cannot borrow `s` as
// mutable more than once at a time
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20same%28a%3A%20%26mut%20String%2C%20b%3A%20%26mut%20String%29%20-%3E%20bool%20%7B%20a%20%3D%3D%20b%20%7D%0A%0Afn%20main%28%29%20%7B%0A%20%20%20%20let%20mut%20s%20%3D%20String%3A%3Afrom%28%22abc%22%29%3B%0A%20%20%20%20println%21%28%22%7B%7D%22%2C%20same%28%26mut%20s%2C%20%26mut%20s%29%29%3B%0A%7D%0A)

</details>

So write `const` wherever a function only reads.

<!-- cpp-ok: 2dok -->
**Accepted: const where the function only reads.** `same(s, s)` compiles once both parameters are `const`, and `append` is called with two different strings.

```cpp
void append(std::string &out, const std::string &in) { out += in; }

bool same(const std::string &a, const std::string &b) {
  return a == b;
}

append(s, t);  // ok: two different strings
same(s, s);    // ok: neither can write
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.bVDLboMwELz7K0ZErUBFzR1KviQXG5tiFXaRvQRFVf69pjRVEuW4O4-d2Z2ndpitw0cbxXo-qN3_Jkrw9HlQ6sTeQk-TI5snVlVtCF55lhItUxTc7T0V-EZC8dbAU42LUvv9H5MJhqWvoOkMmkfjArhD7HVwNkEh8BIx6jP45MKgp3dlmAdEPbr8yTH9NIJZEwQncyBoNA3MbwpPkqw95QlWuJNENLdznmnTZkX9wJJHlnXdxro-qIQUNZD68lcFWRjWd50LjtaIqyhePac0SZdnL_ZIWbk1TPpY3BiQ89KnF7WasAQvTl3UDw)

Library callbacks get the same fix: see [functions the library calls](#functions-the-library-calls).

##### How callers are checked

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
compile. [Proof](#proof) shows the rules are sound across calls at any depth.

##### Functions the library calls

<!-- example: 2c -->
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

<details><summary>Rust equivalent</summary>

```rust
vs.iter().zip(vs.iter())
  .all(|(a, b)| { a[0] = b[0]; true })
// error[E0594]: cannot assign to `a[_]`,
// which is behind a `&` reference
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20main%28%29%20%7B%0A%20%20%20%20let%20mut%20x%20%3D%20%5B1%2C%202%5D%3B%0A%20%20%20%20let%20vs%20%3D%20vec%21%5B%26mut%20x%5B..%5D%5D%3B%0A%20%20%20%20%2F%2F%20A%20closure%20given%20to%20an%20iterator%20adaptor%20gets%20shared%20references%2C%0A%20%20%20%20%2F%2F%20and%20zip%20may%20hand%20it%20the%20same%20element%20twice.%0A%20%20%20%20let%20same%20%3D%20vs.iter%28%29.zip%28vs.iter%28%29%29.all%28%7C%28a%2C%20b%29%7C%20%7B%0A%20%20%20%20%20%20%20%20a%5B0%5D%20%3D%20b%5B0%5D%3B%20%2F%2F%20error%3A%20a%20is%20behind%20a%20%26%20reference%0A%20%20%20%20%20%20%20%20true%0A%20%20%20%20%7D%29%3B%0A%20%20%20%20println%21%28%22%7B%7D%22%2C%20same%29%3B%0A%7D%0A)

</details>

A lambda or function passed to an algorithm, and operators like `<`, `==` and `=`, follow one contract:
- its reference and view parameters may be the same object;
- where the library stores its result back over an argument (`std::transform` in place, `std::accumulate`), the
  result can't borrow from the arguments;
- a `mutable` one doesn't keep a view or iterator from one call to the next.

<!-- cpp-ok: 2ok -->
**Accepted: one argument, overlapping read-only views.** The nested views of 2b, read-only. They overlap, but nothing writes through them, so nothing frees.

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

#### 3. Borrows are invalidated when their memory may be freed or moved

<!-- example: 3 -->
**A reference kept across `push_back`.** `push_back` may move the elements to a bigger buffer, so `r` points at freed memory. Writing `v[1]` first is fine: it doesn't move anything.

```cpp
std::vector<int> v = {1, 2};
int &r = v[0];
v[1] = 7;        // ok: can't move the buffer
v.push_back(3);  // may move the buffer r points into
r = 5;
```

```text
example.cpp:5:12: error: 'r' points into 'v', which a later call may move or free before 'r' is used
    5 |   int &r = v[0];
      |            ^
example.cpp:7:5: note: this call may move or free what 'v' holds
    7 |   v.push_back(3);  // may move the buffer r points into
      |   ~~^~~~~~~~~~~~
example.cpp:8:3: note: 'r' is used here; keep an index instead of a reference, iterator or view, or take it again after the call
    8 |   r = 5;           // error: r is used after push_back
      |   ^
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.XY_dqgIxDITv-xQDgj8g_iLCruuLiBzqblaLbippWhHx3aVH8cJcJpP5ZnqO60tsCJtEtXrZGuNY0VnHwxEeBgjaFMX7uHGsWyRUeMzHWDxLA2R1X1Ah7Wb7vEi7-R4V1iU-M53CnwvcxKnjIyyDLtQRK2rLA0XnE0FPhENsW5JsMbnGcPo72Po8XI7Kf4vO3n-VEFy9Yw05hDdAjrH6ct9oEvFSQOACYqAGtlUSfAH5jTQKfwo8zQs)

<details><summary>Rust equivalent</summary>

```rust
let mut v = vec![1, 2];
let r = &mut v[0];
v[1] = 7;
v.push(3);
*r = 5;
// error[E0499]: cannot borrow `v` as
// mutable more than once at a time
// (at v[1] = 7)
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20main%28%29%20%7B%0A%20%20%20%20let%20mut%20v%20%3D%20vec%21%5B1%2C%202%5D%3B%0A%20%20%20%20let%20r%20%3D%20%26mut%20v%5B0%5D%3B%0A%20%20%20%20v%5B1%5D%20%3D%207%3B%20%2F%2F%20error%3A%20Rust%20ends%20r%20at%20any%20other%20use%20of%20v%0A%20%20%20%20v.push%283%29%3B%0A%20%20%20%20%2Ar%20%3D%205%3B%0A%20%20%20%20println%21%28%22%7B%3A%3F%7D%22%2C%20v%29%3B%0A%7D%0A)

</details>

Rust ends the borrow at any other use of `v`. Safe C++ invalidates it only where the memory may be freed, moved or
destroyed: a non-const method on the object, or passing the object by non-const reference or pointer. A const call
doesn't end anything. A field you didn't pass is untouched (`f(s.w)` leaves `s.v[0]` alone). A borrow is a reference,
pointer, iterator or view, tracked by path: a variable, then fields, then elements (`s.v[0]`).

<!-- cpp-example: 3a -->
**Growing a vector inside a loop over it.** `push_back` may move the buffer the loop is reading: a use after free.

```cpp
std::vector<int> v = {0, 1};
for (int &x : v)
  if (x == 0)
    v.push_back(1);
```

```text
example.cpp:4:17: error: the range-for loop's iterator points into 'v', which a later call may move or free before the range-for loop's iterator is used
    4 |   for (int &x : v)
      |                 ^
example.cpp:6:9: note: this call may move or free what 'v' holds
    6 |       v.push_back(1);
      |       ~~^~~~~~~~~~~~
example.cpp:4:15: note: the range-for loop's iterator is used here; loop over indexes instead, or collect the changes and make them after the loop
    4 |   for (int &x : v)
      |               ^
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.JctBCoMwFADR_T_FQKEkUIpuo_EqYqPST9tYNAZBvHspLofHXDSG99oP1HkIaZob0Zj4dBqNZRdYUu_cabXG1JDx7MWN8qgExmnG_JfrhiNbAdARs-E9xdmQ7991ebaPLrxMaSs55Ac)

Some container calls end only iterators, because the standard says they move and free no element: inserting into
`std::list`, `std::map`, `std::set` and the unordered containers, pushing at either end of a `std::deque`, and an
unordered `rehash`. A reference, pointer, span or string_view into an element stays valid across them.

<!-- cpp-ok: 3ok -->
**Accepted: a list keeps its elements, and borrowing again after `push_back`.** A borrow ends only where its memory may be freed or moved.

```cpp
std::list<int> l = {1, 2};
int &first = l.front();
l.push_back(3);   // ok: a list never moves its elements
first = 5;

std::vector<int> v = {1, 2};
v.push_back(3);   // may move the buffer
int &r = v[0];    // ok: borrowed after push_back
r = 6;
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.ZY_NasNADITveoqBQHFoiftDe7Bjv0gpZW3LZMl6t2jlLSXk3cs6caD0NkIzo08b63s3D4y9s1Fb2tzmxL0GaYmsV0zG-mKLEwFRh6rK5r312sKhwenpAc_nmoDsvRutREUDtxsleC22eVOWCMcKBjkKz4kFU0gcYTWCHU_sNRLgdl9zPHx2pj8WL0t07Xutab1_gbsQpD8EZYnJ_CzV0AOjm8eRhYD0r_eK1AWR8M0DzKgsuLnWdwQN0vvjR45k_bYI1ln8Fe0eUtOZfgE)

#### 4. Borrows carry the lifetimes of what they borrow from

<!-- example: 4 -->
**Returning a borrow of a local.** `before` returns the part of `s` before `sep`, so `before(trimmed, "=")` returns a view of `trimmed`, which is destroyed when `dangles` returns.

```cpp
std::string_view before(const std::string &s,
                        const std::string &sep) {
  return std::string_view(s).substr(0, s.find(sep));
}
std::string_view dangles(const std::string &line) {
  std::string trimmed = line.substr(1);
  return before(trimmed, "=");
}
```

```text
example.cpp:16:17: error: stack memory associated with local variable 'trimmed' is returned [-Werror,-Wlifetime-safety-return-stack-addr]
   16 |   return before(trimmed, "=");  // error: the result borrows from trimmed
      |                 ^~~~~~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.jZFBboMwEEX3PsVXIlVYRdBuQ8kReoXKwJBYARvNmERp1btXTklLExbdjb7nz7w_XltXd2NDeJHA1u22an2jvB0tnbZK5TlePYxzPphgvdsg7AlMMnYBVmAwWKoJvoUUEBqi6F13hpDhek8NWs-ZktBsNrPRqKj1TEntnQTMXvEgKZZUGjQ-FMAURna4HZiIzmSsJHDylEKy1romiSZdqE91v_9A56XlnXX0vWcux1wlVuWq-AWYAkRDGht0AeQ5Wuvoz5Eqz-xP01Fa9j2iZZGpMW7XkfyfK7Dte2pQXmZe8z_re8ypM40hJlJi9ryIeqGcHBHUuoDeWJfcE5h4l0N5XKWoYolYz9bHMxudiX2nROPxJ2J11eLvfAE)

<details><summary>Rust equivalent</summary>

```rust
fn before<'a>(s: &'a str, sep: &str) -> &'a str {
    match s.find(sep) { Some(i) => &s[..i], None => s }
}

fn dangles(line: &str) -> &str {
    let trimmed = line[1..].to_string();
    before(&trimmed, "=")
}
// error[E0515]: cannot return value
// referencing local variable `trimmed`
```

[Open in the Rust Playground](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=%2F%2F%20Rust%20needs%20a%20lifetime%20here%3A%20with%20two%20reference%20parameters%20it%20can%27t%0A%2F%2F%20tell%20which%20one%20the%20result%20borrows%20from.%20Remove%20%3C%27a%3E%20and%20the%20%27a%20marks%0A%2F%2F%20to%20see%20error%5BE0106%5D%3A%20missing%20lifetime%20specifier.%0Afn%20before%3C%27a%3E%28s%3A%20%26%27a%20str%2C%20sep%3A%20%26str%29%20-%3E%20%26%27a%20str%20%7B%0A%20%20%20%20match%20s.find%28sep%29%20%7B%0A%20%20%20%20%20%20%20%20Some%28i%29%20%3D%3E%20%26s%5B..i%5D%2C%0A%20%20%20%20%20%20%20%20None%20%3D%3E%20s%2C%0A%20%20%20%20%7D%0A%7D%0A%0Afn%20key%28line%3A%20%26str%29%20-%3E%20%26str%20%7B%0A%20%20%20%20let%20sep%20%3D%20String%3A%3Afrom%28%22%3D%22%29%3B%0A%20%20%20%20before%28line%2C%20%26sep%29%20%2F%2F%20fine%3A%20the%20result%20borrows%20only%20from%20line%0A%7D%0A%0Afn%20dangles%28line%3A%20%26str%29%20-%3E%20%26str%20%7B%0A%20%20%20%20let%20trimmed%20%3D%20line%5B1..%5D.to_string%28%29%3B%0A%20%20%20%20before%28%26trimmed%2C%20%22%3D%22%29%20%2F%2F%20error%3A%20the%20result%20borrows%20from%20trimmed%0A%7D%0A%0Afn%20main%28%29%20%7B%0A%20%20%20%20println%21%28%22%7B%7D%20%7B%7D%22%2C%20key%28%22k%3Dv%22%29%2C%20dangles%28%22%20k%3Dv%22%29%29%3B%0A%7D%0A)

</details>

Without `<'a>`, Rust refuses `before` itself (`error[E0106]: missing lifetime specifier`): with two reference
parameters it can't tell which one the result borrows from. Safe C++ infers lifetimes from function bodies in the same
file. `before` only searches `sep` and returns a piece of `s`, so it doesn't need an annotation, and `before(line, sep)`
compiles in both. A declaration with no body borrows from
all its reference arguments unless it is marked. That can refuse valid code, but it never accepts a dangling borrow.

<!-- example: 4b -->

<!-- cpp-example: 4b-cpp -->
**A view of a temporary.** The temporary string is destroyed at the end of the line, so `t` points at freed memory when it is used.

```cpp
std::string_view trim(std::string_view s) { return s.substr(1); }

std::string_view t = trim(std::string("  hi"));
std::printf("%zu\n", t.size());
```

```text
example.cpp:8:29: error: temporary object does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
    8 |   std::string_view t = trim(std::string("  hi"));
      |                             ^~~~~~~~~~~~~~~~~~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.Zc3LCsIwEAXQ_XzFJUVIQIpuW-2XCKJN1AEbJTNRaOm_u_CBkO3hPiqO_TX7gE0v6vnWUfUT0cTxXMr-weHZEYn6pvkjaOLBFioOE1LQnCKklnwUTXbtWsxEHBXDgaN1mAgoF7EtVq0BLmyca7-Ne-KoJ2sWY95Fs4TWwmOw78TnedXSTC8)

##### Writing lifetimes yourself

When a body is in another file, or a class holds borrows that die at different times, use these annotations. They
match Rust's lifetime parameters:

| Annotation | Says | Rust | Needed when |
|---|---|---|---|
| `[[clang::lifetimebound]]` on a parameter: `std::string_view first(const std::string &s [[clang::lifetimebound]]);` | the result borrows from this parameter | `fn first<'a>(s: &'a String) -> &'a str` | a declaration with no body returns a borrow of only some of its arguments |
| `[[clang::lifetime_params(key, val)]]` on a class, `[[clang::lifetime(key)]]` on each field (4c) | the class holds borrows with these lifetimes, and which one each field has | `struct Entry<'k, 'v> { k: &'k str, v: &'v str }` | a class holds a borrow; each field is then tracked on its own |
| `[[clang::lifetimes(key = a, val = b)]]` on a function (4c) | which argument fills which lifetime of the result | `fn make<'a, 'b>(a: &'a str, b: &'b str) -> Entry<'a, 'b>` | a declaration with no body returns a class with lifetime parameters |
| `[[clang::lifetime_capture_by(out)]]` on a parameter (4d) | the parameter is stored in `out`, so it must outlive `out` | `fn push<'out, 's>(out: &mut Vec<&'out str>, s: &'s str) where 's: 'out` | a function stores a borrow into a container of views it is passed |

<!-- cpp-example: 4c -->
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
example.cpp:23:18: error: stack memory associated with local variable 'key' is returned [-Werror,-Wlifetime-safety-return-stack-addr]
   23 |   Entry e = make(key, name);
      |                  ^~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.xZFBasMwFET3OsXQQLGoafZyk11PEUxQ5O_ESJaKJNuE4LsXOSF1a--7HT3mz4w2jVWmqwgfKsSqcXu2eSoh-sael8qxb2jYMxai71TE4aCMtGchTFNTbFo6fkkv25BpuubopeFliU8b_RU3hiWeuISEWAkxuwBdrOIPxwXeJ3y6k3HsUFEtOxN_xKV_vmLCIaAzzXP0Wc9xG9lYMLZIMbXDDnJqiB1OvCzZvWUrNWXK2RDn_niVOVbUEy_SlH9zSNPR0dVrPla2xKct5_I9z0zJXrR44XhD4p8zgLC7J5y-xyav9Ogpdt6C3vsCwHYLpwV6nJz3bgiovWsnOMdwadQF8UJQ0hjycIMNbFwpoen6LxX0owJ577yA_t0iJTdOSZPusZF9Aw)

<!-- cpp-example: 4d -->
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
example.cpp:18:17: error: local variable 'tmp' does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
   18 |     keep(names, tmp);                 // error: names outlives tmp
      |                 ^~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.dVDbbsIwDH3PV1hFm1Kpou-F8SMMVaE1LGpzUex0gol_n5oOKGzzS-Kjo3PxQtumjy3CuiFutduIxQ0hDtoefyP1oPFzDg_YsAsbIcoSCDQBsQvYgrbgIhdADghMJB7XXg84vksxON1Ch-glcVtVk8o6_edG8DqKCLjNMwMIttumV_ZYVb0-IGuDdaM8x4D1_iRd5Hy3y-FLQDL2kT7qvWo6SflKXITQlsEobeXEmelDh57hbQ7JLGFWGczy1ZX-b3irDNJIS0XTViTVfHVvdJ2yBNdVk-nPqWhSEJCiPYZj45-zMRrvggqnWcBHbzb-D-uyBAzBhWqyu7uz8QLgcu3pg7Z8kNnLOb7brJjYS9JnlHk65jc)

<!-- cpp-ok: 4ok -->
**Accepted: a view used while its string lives.** The result of `first_word` borrows from `s` and is used while `s` is alive.

```cpp
std::string_view first_word(const std::string &s) {
  return std::string_view(s).substr(0, s.find(' '));
}

std::string s = std::string("hello world");
std::string_view w = first_word(s);  // borrows s
std::printf("%zu\n", w.size());      // s still alive
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.ZU_bagIxEH3PVxxWWhOQjc-u-hV9LIhusnUgJmUmMWDpv5et1KZ03ubcOGdBcQzFeWxHyY7SXi0eiGSm-PYfOVzJ171S1uLl7MFeSsg4JeZUBROnC6RXkt1m0xgwEUs-1MROjylKRqPAsxh8KIB9Lhxb6tusxfRSTpJZr1eQfqLo9BJLYwb1qRTFjMuRor6HtMGCXfvr7uxDSKiJg-vM8Fd9L1qxa8uKGQBrHwPlx_POFPOku6dbeY3dCrUXunltZv181kIgmULAMdDV_85bz62_AA)

#### Compared with Rust

When the checker can't prove a program safe, it refuses it. Rust requires lifetimes in signatures. Safe C++ infers
them and refuses when inference isn't enough.

| Rule | Same in both | Safe C++ accepts more | Rust accepts more | The fix when refused |
|---|---|---|---|---|
| 1. All memory access is explicit and analyzable | mutable globals refused, atomics allowed | | a struct holding a reference is one line (`Holder<'a>`); Safe C++ needs `[[clang::lifetime_params]]`, `[[clang::lifetime]]` and a constructor | pass the global as a parameter, or make it const; mark the field that borrows, or store an owning value or an index |
| 2. Borrows that meet at a call don't overlap | same answers at a call; a callback can't write through what it's handed | | | pass the object once; give a callback const or by-value parameters |
| 3. Borrows are invalidated when their memory may be freed or moved | using a reference after `push_back` is refused | writing another element while holding a reference (`v[1] = 7`); inserting into a list or map | | take the borrow again after the call |
| 4. Borrows carry the lifetimes of what they borrow from | returning a borrow of a local is refused | no lifetime to write when the body is in the same file | a declaration in another file names in its signature the argument it borrows from; Safe C++ assumes all of them unless marked | `[[clang::lifetimebound]]` on the declaration; `[[clang::lifetime_params]]` on a class holding two borrows that die at different times |

Every refusal names a rewrite. The ones we know of are listed in
[known over-strict refusals](safe-cxx-rules.md#known-over-strict-refusals). The generated library-member tests count
the rest, so a change that loosens a rule shows up as a number.

Two mutable references to the same `int` (`int &a = v[0]; int &b = v[0];`) are allowed, since writing an `int` can't
free anything. It can still be a logic bug, as in any C++. Clang doesn't assume C++ references don't alias, so it
can't miscompile it.

#### Without a new reference type

Rust puts lifetimes in its reference types (`&'a T`), and Carbon ties pointers to the places they point into. C++
code can't change its types without breaking every caller, so Safe C++ keeps ordinary C++ references, pointers,
iterators and views, and puts the same facts in Clang attributes and a table. Four things make that work:

1. **Mutable unless `const` all the way down.** A Rust reference can write only if it is `&mut`. A C++ reference can
   write unless it is `const`, so a missing `const` causes a refusal, never a hole. But `const` in C++ is shallow, so
   the checker reads it deeply: a borrow is shared only if everything it reaches is `const`.

   | Parameters | Called as | Safe C++ | Why |
   |---|---|---|---|
   | `const std::span<Node> &a, const std::span<Node> &b` | `cmp(s, s)` | refused | `a[0]` is still a mutable `Node &`, so each is a mutable borrow |
   | `std::span<const Node> a, std::span<const Node> b` | `same(v, v)` | accepted | const all the way down, like Rust's `&[Node]` |
   | `const std::vector<int *> &a, const std::vector<int *> &b` | `bump(p, p)` | refused | a borrow stored inside a class can't be a parameter (SCX0177) |

2. **An exclusivity check at every call.** Two arguments of one call can't overlap if the callee can write through
   either, so the callee can assume its arguments are apart without checking. This replaces the aliasing information
   a C++ declaration doesn't carry: the signature's `const` says which arguments are mutable borrows (see
   [how callers are checked](#how-callers-are-checked)).
3. **Lifetimes from existing Clang attributes.** A function that returns or stores a borrow is described by its
   signature, by default, or with `[[clang::lifetimebound]]` and `[[clang::lifetime_capture_by]]`, which Clang
   already supports (see [writing lifetimes yourself](#writing-lifetimes-yourself)).
4. **A table of the standard library.** Which standard library calls may free or move memory, and which returned
   references are tied to which arguments, is built into the compiler, the way Rust's standard library marks it with
   `&mut self`. That table is trusted, not proven (see [irregular library APIs](#irregular-library-apis)). A new safe
   standard library would replace it with library code, which would be trusted the same way.

Existing C++ code doesn't carry enough information to be proven safe as written, so some of it is refused and has to
be rewritten, as when porting to Rust. What Safe C++ doesn't need is a new reference type or a new standard library.

#### Irregular library APIs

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

#### What this relies on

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

#### Proof

The core rules are modeled in Lean in [safe-c-lean](../safe-c-lean/SafeCxx). The theorem
[`program_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeCxx/Compose.lean) proves them
sound together: a program whose functions all pass the checker never uses memory that was freed or moved. The proof is
by induction on call depth. Each function is proved sound assuming two things of its caller: an argument that can write
doesn't overlap any other argument, and borrows stay alive for the call. Every call the checker accepts is proved to meet
both for the callee.

The proof covers rules 2 and 3, values holding several views, range-for loops, a lambda passed straight to an
algorithm, and a callback the library may hand the same object twice ([`recipients_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeCxx/Recv.lean)). The
rest is checked by tests, thousands of generated programs with ASan deciding which are real bugs: returned borrows
(rule 4) and view classes; rule 1 (globals, `shared_ptr`, threads); and branches and loops other than range-for.

The model was written from the rules, not from the compiler source. It proves the rules sound, not that the compiler
implements them exactly. It assumes two things the compiler decides: which parameters can write (a borrow without
`const` all the way down, at any depth inside the parameter's type), and which calls may free or move memory (the
standard library table and `SafeCXXEffect` notes). It also assumes the standard library does what its specification
says. The most recent soundness holes were in those two decisions, not in the rules, and each decision now refuses
what it can't classify.

<a id="c-temporal-safety"></a>

### Safe C

Safe C enforces the same four rules, in terms of owners (`_Owned` pointers) and borrows (every other pointer):

1. **All memory access is explicit and analyzable.** A global can't hold a pointer unless the pointer is `const`, so a
   function reaches memory only through its arguments.
2. **Borrows that meet at a call don't overlap.** At a call, two arguments can't reach the same owner if the call may change one,
   and `restrict` is refused, because nothing checks its claim that no other pointer reaches the memory.
3. **Borrows are invalidated when their memory may be freed or moved.** Freeing or replacing what an object owns
   invalidates every borrow into it: reading `p` after `free(_Take(b->d))` is refused.
4. **Borrows carry the lifetimes of what they borrow from.** Returning a pointer to a local is refused, and a borrow
   that crosses a call is described with `_Noescape`, `_Until_next_call`, `_In_pool` or `_In_pool_of`.

Rule 2 at a call:

<!-- c-example: grow -->
```c
struct Buf { int *_Owned _Nullable data; };
void grow(struct Buf *b, int *x);

grow(b, b->data);
// error: two arguments of 'grow' reach the same owner and it may change one; make that parameter 'const', or pass a copy
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.ZZDNSsQwFIX3eYoDgnZK7QwurZ2FD6Ag7kRK0tw4wUwy5McpDvPuktZqxWXIuff7zr3QtjdJEu5ClEaLerdlLESf-oj7pHCCthFl93i0JNE9JGO4MATJI29wbhhbr_FEB8N7ChBXASIpRb5C3JGFJy4DhltohQEHp20MeaPL33BGLuI8jnHoAI4UCFxF8lCeqGYfTku8eXcsFnKlqCa9YYUTwxgtumf-ToW43mbF1aphwPcDLfbcGNcXNygR9Cc5VWgbp5BW-JmaJ142r2hRDg07M5ZJe65tkV0m4MJFJIUWp5mw3J7P9CdbCrS4FEn9444NRTXzR7Flq6Tq31qeYvIWm2z3BQ)

Safe C's rules are modeled in Lean too, in [safe-c-lean](../safe-c-lean), with the same limit: the model was written
from the rules, not from the compiler source.

## Spatial safety

Spatial safety means every access stays inside its object. Both languages can prove it at compile time.

<a id="cxx-spatial-safety"></a>

### Safe C++

Pointer arithmetic and indexing a C array or raw pointer are
refused at compile time. Indexing goes through the std containers and views, a range is one container's `begin()`
and `end()`, and a range-for loop can't leave its container.

Mark a function `__bounds_proven` and every `operator[]`, `front`, `back` and `subspan` on `std::vector`,
`std::array`, `std::span`, `std::string` and `std::string_view` in it is proven in bounds at compile time. If one
can't be proven, the compiler emits an error naming the check to add. The libc++ bounds checks in a proven function
fold away at -O2.

Other indexing is checked at run time by hardened libc++, which `-fsafe-cxx` always turns on, and a failed check
stops the program at once. Google turned hardened libc++ on across its production servers and measured an average
0.30% slowdown ([Google Security Blog](https://security.googleblog.com/2024/11/retrofitting-spatial-safety-to-hundreds.html);
[Chandler Carruth on how that cost came down](https://chandlerc.blog/posts/2024/11/story-time-bounds-checking/)).

<a id="c-spatial-safety"></a>

### Safe C

Mark a function `__bounds_proven` and every index and pointer access in it is proven in bounds at compile time, with no
checks left. If one can't be proven, the compiler emits an error naming the check to add. `-fsafe-c-bounds=proven`
does this for every function.

Other accesses are checked at run time by Apple's `-fbounds-safety`, and a failed check stops the program at once.

## Other languages that work this way

Rust ties exclusivity to the type `&mut`. Safe C++ invalidates borrows at operations that may free memory and checks
exclusivity at calls. So do these:

- **Carbon** ([memory safety intro](https://github.com/carbon-language/carbon-lang/discussions/8302)) makes the same
  choice about exclusivity: mutable pointers may coexist, and a container's methods are marked with the places they
  invalidate (`invalidate(^Elts)`), like Safe C++'s standard library table and `SafeCXXEffect`. Carbon puts places
  in its types, where Safe C++ uses attributes. Carbon also accepts `Swap(ref vec[i], ref vec[j])`, which Safe C++
  refuses at the call, as Swift does.
- **Swift** enforces exclusive access to memory ([SE-0176](https://github.com/swiftlang/swift-evolution/blob/main/proposals/0176-enforce-exclusive-access-to-memory.md)),
  mostly at `inout` arguments, with no lifetime annotations in ordinary code. It refuses `swap(&a[0], &a[1])` at the
  call, as rule 2 refuses `g(v[0], v[1])`.
- **Hylo** (formerly Val) has no first-class references. A borrow is tied to a call or a scope, `inout` arguments
  must not overlap, and there are no lifetime annotations.
- **SPARK** (Ada) checks at every call that a parameter that can be written doesn't alias another one. Its pointer
  ownership rules borrow by scope, without lifetime annotations.
- **Fortran** has forbidden passing the same memory to two arguments when one is written since Fortran 77, but
  compilers don't check it. Rule 2 is that rule, checked.

C++ differs in having references, pointers, iterators and views as ordinary values. So Safe C++ adds dataflow tracking
inside each function (rule 3) and limits where a borrow can be stored (rule 1).

## What is checked at compile time and at run time

| Bug | Kind | Safe C | Safe C++ |
|---|---|---|---|
| Use after free, double free, dangling reference | temporal | compile time | compile time |
| Iterator or reference used after the container changes | temporal | compile time | compile time |
| Data race | temporal | compile time | compile time |
| Null dereference | | compile time (`_Nullable` is checked before use) | compile time for a `std::unique_ptr`, `std::shared_ptr` or `std::optional` that may be empty; a raw pointer dereference is checked at run time |
| Read of an uninitialized local | | compile time | compile time |
| Out of bounds | spatial | proven at compile time in a `__bounds_proven` function, which is an error if it can't be proven; otherwise checked at run time | the same with `__bounds_proven` for std containers and views; pointer arithmetic and indexing a C array or raw pointer are refused; other indexing is checked at run time by hardened libc++ |
| Signed overflow, division by zero, shift too far | | stops the program at run time | stops the program at run time |
