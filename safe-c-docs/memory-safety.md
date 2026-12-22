# Memory safety rules

The compiler keeps memory safe by enforcing these 11 rules. Each error code traces back to one of them, and the core
rules are [proved sound in Lean](#proof).

Every example links to the playground. If a rule isn't being enforced, please
[file an issue](https://github.com/safe-c-project/safe-c/issues/new).

| Rule | What it means | Examples |
|---|---|---|
| **1. Typed access** | Memory can't be read as a type it doesn't hold, and calls the checker can't resolve aren't allowed. | [C++](#cxx-1) · [C](#c-1) |
| **2. Mutable aliasing** | Not allowed between a call's arguments, or with anything else the callee can reach. Allowed inside a function. | [C++](#cxx-2) · [C](#c-2) |
| **3. Invalidation** | Freeing, moving or reallocating memory invalidates every borrow into it. A borrow is a pointer, reference, iterator or view that doesn't own its memory. | [C++](#cxx-3) · [C](#c-3) |
| **4. Lifetimes** | A borrow can't outlive its referent, and a returned borrow is tied to specific parameters in the function's signature. | [C++](#cxx-4) · [C](#c-4) |
| **5. Bounds** | Every access is proven in bounds or checked at run time. | [C++](#cxx-5) · [C](#c-5) |
| **6. Initialization** | Uninitialized or moved-from memory can't be read, including during construction and static initialization. | [C++](#cxx-6) · [C](#c-6) |
| **7. Data races** | Threads can share mutable state only through locks or atomics. | [C++](#cxx-7) · [C](#c-7) |
| **8. Ownership** | Every allocation has one owner and is freed exactly once. | [C++](#cxx-8) · [C](#c-8) |
| **9. Encapsulation** | Checked code can't change the private state of `__unsafe` or library code, or turn off a check. | [C++](#cxx-9) · [C](#c-9) |
| **10. Null** | Every dereference of a pointer that may be null is refused or checked at run time. | [C++](#cxx-10) · [C](#c-10) |
| **11. Other undefined behavior** | Code certain to be undefined isn't allowed, such as dividing by a constant zero or not returning a value. | [C++](#cxx-11) · [C](#c-11) |

<a id="cxx"></a>

## Safe C++

<a id="cxx-1"></a>

### 1. Typed access

```cpp
float bits(int x) {
  return *reinterpret_cast<float *>(&x);
}
```

```text
example.cpp:2:11: error: reinterpret_cast is not allowed; it reads memory as a type it does not hold, which can forge a pointer [SCX0050]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.S8vJTyxRSMosKdbIzCtRqNBUqOZSUChKLSktylPQKkrNzCtJLSooSi2JT04sLrFJAyvXstNQq9C05qrl4gJpyk3MzNPQVKiGaTOwVqjlAgA)

Accepted:

```cpp
#include <bit>
float bits(int x) {
  return std::bit_cast<float>(x);
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.NcpNCoAgEAbQ_Zzigza6a63SVcK_YMAMcgJBunsU9NZv4hrLlTJcYFloK4cXBJamuAq6xiDgzHKdFU2SMYFljb6J--qiurZ0E71791yVxvj_bHHTAw)

<a id="cxx-2"></a>

### 2. Mutable aliasing

Two arguments can't overlap if the function can write through either. Inside a function, overlap is fine, and rule 3
catches the bug.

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

Only the signature counts, so write `const` wherever a function only reads:

| Code | Safe C++ |
|---|---|
| `g(x, x)`: two mutable references to one `int` | error |
| `h(x, x)`: a const and a mutable reference to one `int` | error |
| `c(x, x)`: two const references | ok |
| `k(s, s.a)`: the whole struct, and one of its fields as mutable | error |
| `g(s.a, s.b)`: two different fields | ok |
| `g(v[0], v[1])`: two elements of one array or `std::vector` | error |
| `int &r = v[0]; v[1] = 7; r = 5;`: not a call | ok |

See also [views that overlap inside a container](safe-cxx-details.md#views-that-overlap-inside-a-container) and
[functions the library calls](safe-cxx-details.md#functions-the-library-calls).

<a id="cxx-3"></a>

### 3. Invalidation

**A reference kept after the vector grows.** `push_back` may move the elements to a bigger buffer, so `r` points at freed memory. Writing `v[1]` first is fine: it doesn't move anything.

```cpp
std::vector<int> v = {1, 2};
int &r = v[0];
v[1] = 7;        // ok: can't move the buffer
v.push_back(3);  // may move the buffer r points into
r = 5;
```

```text
example.cpp:5:12: error: 'r' points into 'v', which a later call may move or free before 'r' is used [SCX0004]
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

**Growing a vector inside a loop over it.** `push_back` may move the buffer the loop is reading: a use after free.

```cpp
std::vector<int> v = {0, 1};
for (int &x : v)
  if (x == 0)
    v.push_back(1);
```

```text
example.cpp:4:17: error: the range-for loop's iterator points into 'v', which a later call may move or free before the range-for loop's iterator is used [SCX0004]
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

Some container calls end only iterators, because the standard says they move and free no element: inserting into
`std::list`, `std::map`, `std::set` and the unordered containers, pushing at either end of a `std::deque`, and an
unordered `rehash`. A reference, pointer, span or string_view into an element stays valid across them.

<a id="cxx-4"></a>

### 4. Lifetimes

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
example.cpp:16:17: error: stack memory associated with local variable 'trimmed' is returned [SCX0215]
   16 |   return before(trimmed, "=");  // error: the result borrows from trimmed
      |                 ^~~~~~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.jZFBboMwEEX3PsVXIlVYRdBuQ8kReoXKwJBYARvNmERp1btXTklLExbdjb7nz7w_XltXd2NDeJHA1u22an2jvB0tnbZK5TlePYxzPphgvdsg7AlMMnYBVmAwWKoJvoUUEBqi6F13hpDhek8NWs-ZktBsNrPRqKj1TEntnQTMXvEgKZZUGjQ-FMAURna4HZiIzmSsJHDylEKy1romiSZdqE91v_9A56XlnXX0vWcux1wlVuWq-AWYAkRDGht0AeQ5Wuvoz5Eqz-xP01Fa9j2iZZGpMW7XkfyfK7Dte2pQXmZe8z_re8ypM40hJlJi9ryIeqGcHBHUuoDeWJfcE5h4l0N5XKWoYolYz9bHMxudiX2nROPxJ2J11eLvfAE)

**A view of a temporary.** The temporary string is destroyed at the end of the line, so `t` points at freed memory when it is used.

```cpp
std::string_view trim(std::string_view s) { return s.substr(1); }

std::string_view t = trim(std::string("  hi"));
std::printf("%zu\n", t.size());
```

```text
example.cpp:8:29: error: temporary object does not live long enough [SCX0215]
    8 |   std::string_view t = trim(std::string("  hi"));
      |                             ^~~~~~~~~~~~~~~~~~~
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.Zc3LCsIwEAXQ_XzFJUVIQIpuW-2XCKJN1AEbJTNRaOm_u_CBkO3hPiqO_TX7gE0v6vnWUfUT0cTxXMr-weHZEYn6pvkjaOLBFioOE1LQnCKklnwUTXbtWsxEHBXDgaN1mAgoF7EtVq0BLmyca7-Ne-KoJ2sWY95Fs4TWwmOw78TnedXSTC8)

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

If the body is in another file, or a class holds borrows, you may need to
[write the lifetimes yourself](safe-cxx-details.md#writing-lifetimes-yourself).

<a id="cxx-5"></a>

### 5. Bounds

```cpp
#include <vector>
int third(const std::vector<int> &v) {
  const int *p = v.data();
  return p[2];
}
```

```text
example.cpp:3:18: error: a raw pointer from data(), begin() or end() is not allowed; nothing bounds the pointer [SCX0126]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.NcxBCoMwEEbh_Zzih4IkXYi4NNaLlC5CEnDAjhLHbMS7Syuuv8d7sIRpiwl9SUHnPBCLQkfO0YRZVsWqsesu7Fl0QFUsdgIu_uXPBS-UOnr1xjoCctItC5Z3-3F00P_59SzGYr-xcTjoBA)

Accepted: `v[2]` is checked at run time, and stops the program if `v` has fewer than three elements.

```cpp
#include <vector>
int third(const std::vector<int> &v) {
  return v[2];
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.U87MS84pTUlVsClLTS7JL7LjyswrUSjJyCxK0UjOzysuUSguSbGygkjaZOaV2CmolWkqVHMpKBSllpQW5SmURRvFWnPVcoE15iZm5mloKlTDJA2sFWq5AA)

With `__bounds_proven`, an index the compiler can't prove is an error:

```cpp
#include <cstddef>
#include <span>
__bounds_proven
int get(std::span<const int> a, std::size_t i) {
  return a[i];
}
```

```text
example.cpp:5:10: error: Safe C++ cannot prove 'i < a.size()' for 'a[i]' [SCX0228]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.PYzBCsIwEAXv-xUPemnBg-e25EdEQkxWWdBNSTY9WPrvoqLXmWE60XhviTHHainx1VH3R3UJ6sj7S26aql9KXllJ1HBj66ulcXwnc8xaDaLmEA74cnmyN8iAjYDC1ooinOQ80U6fxSOI9gO2nzxO2OkF)

Accepted: the check comes first.

```cpp
#include <cstddef>
#include <span>
__bounds_proven
int get(std::span<const int> a, std::size_t i) {
  if (i >= a.size()) return 0;
  return a[i];
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.RY1BCsIwEEX3c4oP3SQg4rqtuYhIiE0qAzopydSFpXeXKuru8_6D17AMtzkm9EPVGNPoqPmhOgVx5P0lzxKrn0p-JCEWxTWpqRrbdlP6IUtVsKhD2OHD-Zm8gi0WAniEYbgjwn47jLUoSeciOHSE7w4nPne00rtwDyzGYvmLWOkF)

<a id="cxx-6"></a>

### 6. Initialization

```cpp
int sign(int x) {
  int s;
  if (x > 0) s = 1;
  return s;
}
```

```text
example.cpp:3:7: error: variable 's' is used uninitialized whenever 'if' condition is false [SCX0218]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.NYoxDoAgEMD2e0VH2HAm-BcHNTd4A2BCQvi7ucGtaavWaXpbUOuMyBRwbNnhIgx2UqRR2NzVs7_VvC8RP59DLUTmX1JmyQc)

Accepted:

```cpp
int sign(int x) {
  int s = 0;
  if (x > 0) s = 1;
  return s;
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.NYoxCoAwEAT7e8WUSRfroH-xULnCK5IIgZC_ywl2s7Oj1qh6WVBr9MgQcKyspOzjJHQ2Uvzc4q4c7SlGzTJFvL53tRAZ_5MyU14)

<a id="cxx-7"></a>

### 7. Data races

```cpp
#include <thread>
void count() {
  int hits = 0;
  std::jthread t([&hits] { hits++; });
  hits++;
}
```

```text
example.cpp:4:18: error: '[&hits] { hits++; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.LczBCkBAFIXh_X2KU0pkY23wIrKQmXLFVeOOjebdNVieztefscxbsA6tLt5NtqfrYIv5CKJFiZsAFsXCeqJDbQg41TbN-nFoMeTpHHG_qKoMYpnYvygSpcI-saQgvNPgBbVBpAc)

Accepted:

```cpp
#include <atomic>
std::atomic<int> hits;
void count() { hits++; }
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.U87MS84pTUlVsEksyc_NTLbjKi5JsbKCcGwy80rsFDIyS4qtucryM1MUkvNL80o0NBWqwYLa2tYKtVxcmXklCrmJmXlg8aLUktKiPAUDkAwA)

<a id="cxx-8"></a>

### 8. Ownership

```cpp
void f() {
  int *p = new int(1);
  delete p;
}
```

```text
example.cpp:2:12: error: 'new' is not allowed; a raw owning pointer could be freed twice or used after it is freed [SCX0048]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.K8vPTFFI09BUqOZSUMjMK1HQKlCwVchLLQdxNAw1rbkUFFJSc1JLUhUKrLlqubhAanITM_NAWhSKUktKi_IUDKwVarkA)

Accepted:

```cpp
#include <memory>
void f() {
  auto p = std::make_unique<int>(1);
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.FcsxCoRADAXQPqf4YKOdtup6FRmcLITdyeiYCCLeXXz9q0SXv0fGmDjlck50ZIn41g0uAoJbxooPdot9n8KPZ1fZnEdRm-quGegmEjWkIPomFDYvinbATQ8)

<a id="cxx-9"></a>

### 9. Encapsulation

`Samples::get` is `__unsafe` and trusts `size`. If any code could change `size`, `get` could read out of bounds.

```cpp
class __unsafe Samples {
public:
  int size = 0;
  int get(int i) const;   // trusts 'size'
};
void f(Samples &s) { s.size = 1000; }
```

```text
example.cpp:6:24: error: a field of an __unsafe class reached from outside the class is not allowed; its unchecked code relies on its fields changing only through its methods [SCX0090]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.XcxBDsIgEIXhPad4K0s3FrcQT-EBGqzUTEJpw0AXkt7dYNCFq8nL_Pkmb5kxjjmwnR1udtm8YxSx5bunSQuAQgLTy-EKZdp-uiTrpR7TGjgZAMOAFDMnRlfzThxG7Cs9MMsve-IeBXxu3EUpZXAIUanWaP1voyC6lGMA_eLFUpDVap8P8wY)

Accepted:

```cpp
class __unsafe Samples {
public:
  void clear() { size = 0; }
  int get(int i) const;
private:
  int size = 0;
};
void f(Samples &s) { s.clear(); }
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.XY4xDsIwEAT7e8VWyGkQdSxewQMiYy7oJMeJfE4KrPwd2QopqK7Ym9n1waliGNaobmQ83LQEVhRa1mcQ3xOwzfKCD-yS6VCg8mHccbPYCZCY8eZs6pUOfo6aLS1JNpe50jU4EdotNd1ofk0XbdLrUVCtVJkj7_t_OwoS5zVFyPk8OYlt3JG0cV8)

<a id="cxx-10"></a>

### 10. Null

```cpp
#include <memory>
int f() {
  std::unique_ptr<int> p;
  return *p;
}
```

```text
example.cpp:4:10: error: dereferencing 'p', which may be null here is not allowed in Safe C++; check it first (if (p)), or give it a value [SCX0216]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.NcsxCoAwDAXQPaf44KJOzm3pVURshYCNtaaDiHcXBefHa1jmtYYIl2LayumJRbG0HS4CDg3GVOG9xjFrcSzqkS0BJWotgj5buuk7aWJ520-DxU0P)

Accepted:

```cpp
#include <memory>
int f(const std::unique_ptr<int> &p) {
  if (!p) return 0;
  return *p;
}
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.RcwxCoAwEAXRfk_xRZDEylrFq4jECAtmjXFTiHh3QRC7KR5Tsrg1zx598GFL50AsisW4TQ7FoXPbZuE9-zFq6ll0QBUtLgJ4gSmiRfKak6DpCF_XsaOb3lWYWIzF9TPc9AA)

<a id="cxx-11"></a>

### 11. Other undefined behavior

```cpp
int f(int x) { return x / 0; }
```

```text
example.cpp:1:25: error: division by zero is undefined [SCX0226]
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.y8wrUUjTyMwrUajQVKhWKEotKS3KU6hQ0FcwsFao5eICyeQmZuZpIMmCZQA)

Accepted:

```cpp
int f(int x, int y) { return y == 0 ? 0 : x / y; }
```

[Open in the Safe C++ playground](https://safe-c-project.github.io/playground/#lang=cpp&code=d.y8wrUUjTyMwrUajQUQBRlZoK1QpFqSWlRXkKlQq2tgoGCvYKBgpWChUK-gqV1gq1XFwgZbmJmXkaSEoNQDIA)

<a id="c"></a>

## Safe C

In Safe C an owner is an `_Owned` pointer, and every other pointer is a borrow.

<a id="c-1"></a>

### 1. Typed access

```c
struct Node { int *_Nullable next; };
void f(struct Node *n) {
  long *bits = (long *)n;   // the same bytes, as a number
  *bits = 64;               // now 'next' points at address 64
}
```

```text
example.c:3:16: error: converting 'struct Node *__single' to 'long *' can treat memory as the wrong type [SC0038]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.TY5BasNAEATv-4q6WRIG-WB8EfmCv2BW1jhZkGbDzshOEPp7EAGjvjVUQZmX-e5c8yAsJHWa23Uex9iPgsqPd6xdeOY08KhsBzdaswQYs37S9MmND6r_V2sHtC3-JVichP7XxY5EI6Lz1EsJvK3LecP3a1s0vzhsAQe-c1I3ohOHoYgZl3NYQ9hqp5i02vJqFor4XJRTxxr-AA)

Accepted: copy the bytes instead of casting the pointer.

```c
#include <string.h>
float bits(int x) {
  float f;
  memcpy(&f, &x, sizeof(f));
  return f;
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NYtLCoMwEIb3c4ofCpKAlO4tvYvVTDtgJiUZi1a8uwTp9ntcRIdpHgPuxbLo6_p-EE-pNzzFihM1LB4bASfljoAY4vBZXcMtmqVFkV9I7Nj7KnOwOWsNd6L6x17UfZOMHtvf3jrsdAA)

<a id="c-2"></a>

### 2. Mutable aliasing

`grow` may free `b->data` while it still has `x`, which points to the same memory.

```c
struct Buf { int *_Owned _Nullable data; };
void grow(struct Buf *b, int *_Nullable x);
void f(struct Buf *b) { grow(b, b->data); }
```

```text
example.c:3:25: error: two arguments of 'grow' reach the same owner and it may change one; make that parameter 'const', or pass a copy [SC0016]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.lYxBCoMwEEX3nuIvjVhwH-iiB7BHkIyJJZBGiJMqBO9eUkOly-6GP--9hUMcGbc4IcF6RjPcV280hj46p8gZaMVKYpfVa7YajzCv9XJaDbXF-wqbKOz0CwqkQ6cWdLnmrpDYqz_CSKgzLUiWY_sUMvhU1h8bEoLhGDy6_H0D)

Accepted: pass the value.

```c
struct Buf { int *_Owned _Nullable data; };
void grow(struct Buf *b, int x);
void f(struct Buf *b) { grow(b, b->data ? *b->data : 0); }
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.hYxBCsIwFET3PcUsm1ChawMKHkCPUPJNKoGYQvpjC6F3l7QVceVumDdvRo7pzrikHhkuMGR3m4I16K7Je03ewmjWCouqXoMzeMRhqsevJalZvVnsg_6XCuTNoQZ0OJUznCE_8YhWKCzVv3Nk1GUiSO1hXrVCn9qFrUNGtJxiQFvoGw)

<a id="c-3"></a>

### 3. Invalidation

```c
#include <stdlib.h>
struct Buf { int *_Owned _Nullable data; };
int f(struct Buf *b) {
  int *_Nullable p = b->data;
  free(_Take(b->data));
  return p ? *p : 0;
}
```

```text
example.c:6:10: error: 'p' is tested after '_Take' on line 5 [SC0001]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.Tc2xCsIwGATg_X-KA5ekoHQ2WsEH0MW9JM1fDMa0pIkOpe8uLVVc7-7jNi40PlvGYUjWO7O7VzSkmJuEc24xwoWEor6-A1vUl-y9Np5hddIKk6K5bsWfKIzESFjdD_Q4wmyrxRHQRmZR3_SDxZpKOeeRU44BPU4oeuxRKppoOXlqF8Src1Zi_M5KhYk-)

Accepted: read it before the `free`.

```c
#include <stdlib.h>
struct Buf { int *_Owned _Nullable data; };
int f(struct Buf *b) {
  int *_Nullable p = b->data;
  int first = p ? *p : 0;
  free(_Take(b->data));
  return first;
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.Tc2xCsIwFIXhPU9xwCUpKJ2NreAD6OJekuYGgzEtaaJD6btLaxXX-5-Pu3Gh9dkQDkMy3undrWZDirlNOGWLES4kFM3lFcigOWfvlfYEo5KSmCSbs-V_otACI8PqfqBHBb2tF7dW6-KQUKHHEUWPPcq52EjEm6u6E1_3Qsz3SCnH8EGSTWz5_FAu8GfnjMD4XZQSE3sD)

<a id="c-4"></a>

### 4. Lifetimes

```c
int *f(void) {
  int x = 1;
  return &x;
}
```

```text
example.c:3:3: error: this returns a pointer to 'x', which ends with the function [SC0011]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUdBK0yjLz0zRVKjmUlDIzCtRqFCwVTC05lJQKEotKS3KU1CrsOaq5eICSeUmZubBVMOkDawVarkA)

Accepted:

```c
int f(void) {
  int x = 1;
  return x;
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUUjTKMvPTNFUqOZSUMjMK1GoULBVMLTmUlAoSi0pLcpTqLDmquXiAsnkJmbmwRTDZA2sFWq5AA)

A borrow that crosses a call can be described with `_Noescape`, `_Until_next_call`, `_In_pool` or `_In_pool_of`.

<a id="c-5"></a>

### 5. Bounds

```c
int third(const int *p) {
  return p[2];
}
```

```text
example.c:2:11: error: array subscript on single pointer 'p' must use a constant index of 0 to be in bounds
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUSjJyCxK0UjOzysuUcjMK1HQKtBUqOZSUChKLSktylMoiDaKteaq5eICyeUmZuZplOVnpmgqVMMUGFgr1HIBAA)

Accepted: `__counted_by(n)` says how many elements there are, and `p[2]` is checked against it at run time.

```c
int third(const int *__counted_by(n) p, int n) {
  return p[2];
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUSjJyCxK0UjOzysuUcjMK1HQio9Pzi_NK0lNiU-q1MjTVCjQAYvnaSpUcykoFKWWlBblKRREG8Vac9VycYGkchMz8zTK8jNTNBWqYQoMrBVquQA)

With `__bounds_proven`, an index the compiler can't prove is an error:

```c
__bounds_proven
int get(const int *__counted_by(n) a, int n, int i) {
  return a[i];
}
```

```text
example.c:3:10: error: Safe C cannot prove '0 <= i && i < n' for 'a[i]' ('a' holds 'n' elements) [SC0031]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NYxBCoQwEATv84o-JssevPuURYZogsxhZyROhEX8u-jiqamiaObRmuaVl2pbURJ1zMXDZLo6LnoxT9bUS-bxFzQivW-v_5GInYBavFVF-sjQ00H3zzeJhs0kR-xP0PU46AQ)

Accepted: the check comes first.

```c
__bounds_proven
int get(const int *__counted_by(n) a, int n, int i) {
  if (i < 0 || i >= n) return 0;
  return a[i];
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.RY3BCsIwEETv-xVzTMRD71V_RGRJm1j24K6kSaG0_fdiRTzNvOHBMHdWNY78zjYlJdGCIRXXm44FHzox91a1pMjd7NQjnI9dvyEeCwHyhBNc0GBdIbhdoR45lZoVTUv49XCXR0sbHUevIOomk-ix_GVstAM)

<a id="c-6"></a>

### 6. Initialization

```c
int sign(int x) {
  int s;
  if (x > 0) s = 1;
  return s;
}
```

```text
example.c:3:7: error: variable 's' is used uninitialized whenever 'if' condition is false [SC0018]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NYq9CoAwDAb3PMU3Nludi76L4A8ZjNBEKZS-u2RwO-5O1GFyahJ1NEYnINBKwIHUsCAzDDOmcHX3p2r0QRTntYqm95aN0f-aCwZ9)

Accepted:

```c
int sign(int x) {
  int s = 0;
  if (x > 0) s = 1;
  return s;
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUSjOTM_TyMwrUajQVKjmUlAAMYsVbBUMrEGcNAWNCgU7BQNNsJghSKwotaS0KE-h2JqrlosLpDo3MTNPoyw_M0VToRoma2CtUMsFAA)

<a id="c-7"></a>

### 7. Data races

```c
static int hits;
void count(void) { hits++; }
```

```text
example.c:1:12: error: 'hits' can be changed by any thread, so two threads could race on it; declare it '_Thread_local' (one per thread, the same as now in a program with one thread), '_Atomic', '_Guarded_by(lock)', 'const' if it never changes, or mark it '__unsafe' if one thread sets it before the others start [SC0024]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.Ky5JLMlMVsjMK1HIyCwptuYqy89MUUjOL80r0QAxNRWqwRLa2tYKtVxcIHW5iZl5cLmi1JLSojwFA5AsAA)

Accepted:

```c
#include <stdatomic.h>
static _Atomic int hits;
void count(void) { hits++; }
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.U87MS84pTUlVsCkuSUksyc_NTNbLsOMqLkksyUxWiHcEiyhk5pUoZGSWFFtzleVnpigk55fmlWiAmJoK1WAJbW1rhVouLpC63MTMPLhcUWpJaVGeggFIFgA)

<a id="c-8"></a>

### 8. Ownership

```c
#include <stdlib.h>
void f(void) {
  int *_Owned _Nullable p = malloc(sizeof(int));
}
```

```text
example.c:4:1: error: 'p' still owns memory when the function returns; free it first, or give it away [SC0004]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NcwxDoMwDEbh3af4pS5Jh6o7hSO0R0CBGNWScSpIQKLi7oiB6U3fu4n1WiLjNeeo0j2-DS1JIgZ3xuNPgFjGvf2sxhHtu6iGThk_1BiDaurdLBunwYll7yvaiU4xBrFrgolzmQzPCjsd)

Accepted:

```c
#include <stdlib.h>
void f(void) {
  int *_Owned _Nullable p = malloc(sizeof(int));
  free(p);
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NcwxDsIwDEbh3af4JZaEAbEHOAIcoUobR1hynSpNQAL17qgD05u-dxCbtCfGZW1JZTw9b_QqkpDdHo8vAWINx-HxNk4Y7l01jspYcMUcVcvkVvlwyU6seR8IyJXZLT7QRrTjOYr9f6jcejWcAzb6AQ)

<a id="c-9"></a>

### 9. Encapsulation

```c
struct _Private Samples { int size; };
void f(struct Samples *s) { s->size = 1000; }
```

```text
example.c:2:32: error: 'size' is a field of 'Samples', which is '_Private': its fields are used only inside '__unsafe', by the functions that keep its promises; call them instead [SC0050]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.NctBCoAgEEbhvaf4lxUEtpY6Q9ABQspgoCycsUXh3cOi9fseS4iTYOwDnVYcBrsdq2PcIC9gupxBMurcacZS8Kd_VHGJG1x32aFFo7U2SErld7Pki_xlE5zE4PHWBw)

Accepted:

```c
struct _Private Samples { int size; };
void samples_clear(struct Samples *s);
void f(struct Samples *s) { samples_clear(s); }
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.jY5BCsIwEEX3OcVftoLgPugZBA8QQp3CQBslM-nCkLvLWLspLly__x5fNJdBEa6Zl6iEW5yfEwkqOCmEX-TRvFsefIesLAwTxdzJam7CQfrvbPyBUPd279Hcf11UhFCSxJGsc7zYLZxx8mgWsadz5NRZzdaZtOT04e4N)

<a id="c-10"></a>

### 10. Null

```c
int f(const int *_Nullable p) {
  return *p;
}
```

```text
example.c:2:10: error: dereference of nullable pointer 'const int *__single _Nullable' [SC0023]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUUjTSM7PKy5RyMwrUdCK9yvNyUlMyklVKNBUqOZSUChKLSktylPQKrDmquXiAqnJTczM0yjLz0zRVKiGSRtYK9RyAQA)

Accepted:

```c
int f(const int *_Nullable p) {
  if (!p) return 0;
  return *p;
}
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUUjTSM7PKy5RyMwrUdCK9yvNyUlMyklVKNBUqOZSUMhMU9BQLNBUKEotKS3KUzCw5lKAsbUKrLlqubhA-nITM_M0yvIzUzQVqhFKFWq5AA)

<a id="c-11"></a>

### 11. Other undefined behavior

```c
int f(int x) { return x / 0; }
```

```text
example.c:1:25: error: division by zero is undefined [SC0051]
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUUjTyMwrUajQVKhWKEotKS3KU6hQ0FcwsFao5eICyeQmZuZplOVnpiCpAMsCAA)

Accepted:

```c
int f(int x, int y) { return y == 0 ? 0 : x / y; }
```

[Open in the Safe C playground](https://safe-c-project.github.io/playground/#lang=c&code=d.y8wrUUjTyMwrUajQUQBRlZoK1QpFqSWlRXkKlQq2tgoGCvYKBgpWChUK-gqV1gq1XFwgZbmJmXkaZfmZKUjKDUCyAA)

## What is checked at compile time and at run time

| Bug | Safe C | Safe C++ |
|---|---|---|
| Use after free, double free, dangling reference | compile time | compile time |
| Iterator or reference used after the container changes | compile time | compile time |
| Data race | compile time | compile time |
| Null dereference | compile time: a `_Nullable` pointer is checked before use | compile time when the checker can see that a smart pointer or `std::optional` may be empty, otherwise run time |
| Read of uninitialized memory | compile time for a local variable; other unset memory reads as zero when built with `safecc` | compile time |
| Out of bounds | run time, or compile time in a `__bounds_proven` function | run time, or compile time in a `__bounds_proven` function; pointer arithmetic and indexing a raw pointer are refused |
| Signed overflow | run time | run time |
| Division by zero, shift too far | run time, or compile time if it's certain | run time, or compile time if it's certain |

A check at run time stops the program before the bad access.

### Bounds checking modes

| Mode | How | An index it can't prove | Run-time cost |
|---|---|---|---|
| **Check only** | run `safecc` or `safec++` with `-fsyntax-only` in CI, and ship with your normal compiler | is left unchecked | none |
| **Default build** | compile with `safecc` or `safec++` | gets a run-time check that stops the program | C: Apple's [`-fbounds-safety`](https://clang.llvm.org/docs/BoundsSafety.html), 1% to 49% [in our ports](guide.md#performance). C++: hardened libc++, [0.30% on average at Google](https://security.googleblog.com/2024/11/retrofitting-spatial-safety-to-hundreds.html) ([how that cost came down](https://chandlerc.blog/posts/2024/11/story-time-bounds-checking/)) |
| **Proven** | mark a function `__bounds_proven` | is a compile error that shows the check to write | no inserted checks |

In C, `-fsafe-c-bounds=proven` makes every function proven. Use it with check only and every index is proven at compile
time, while you still ship with your normal compiler. In C++, mark each function.

`__bounds_proven` covers every index and pointer access in a C function. In C++ it covers `operator[]`, `front`, `back`
and `subspan` on `std::vector`, `std::array`, `std::span`, `std::string` and `std::string_view`.

## Compared with Rust and Carbon

In Rust, while a `&mut` reference is usable, no other usable reference to that memory exists. Safe C, Safe C++ and Carbon
allow several, and refuse a pointer once its memory may have been freed or moved.

| | Rust | Safe C++ | Carbon's strict mode |
|---|---|---|---|
| Two mutable references to one value inside a function | refused | accepted | accepted |
| `f(v[i], v[j])`, where your function `f` takes two mutable references | refused | refused | accepted |
| Reference used after `push_back` | refused | refused | refused |
| What says that `push_back` invalidates references | its `&mut self` parameter | a table in the compiler for the standard library, and API notes for other libraries | `invalidate(...)` in the container's own code |

Carbon's strict mode was [designed but not yet implemented](https://github.com/carbon-language/carbon-lang/discussions/8302)
in December 2026.

`std::swap(v[i], v[j])` is accepted, because swapping an element with itself is harmless.

## Proof

The core rules are proved sound in Lean:

| | What is proved | Theorem |
|---|---|---|
| **Safe C++** | no use after free or after move, across calls (rules 2 and 3) | [`program_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeCxx/Compose.lean) |
| **Safe C** | bounds, null and initialization | [`safe_c_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeC/Sound.lean) |
| **Safe C** | no use after free, double free or dangling stack access | [`own_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeC/OwnSound.lean) |
| **Safe C** | no data races, for every thread schedule | [`thread_sound`](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeC/ThreadSound.lean) |

The proofs cover a model of the rules, not the compiler's code, and assume that the standard library does what its
specification says. Tests and thousands of generated programs, run under ASan, check the rest.
