# Exclusivity and aliasing

_How Safe C and Safe C++ stop aliasing bugs without a new reference type._

Exclusivity and aliasing are two of the most important topics in memory safety for languages without a garbage collector, like C, C++ and Rust. This page describes Safe C and Safe C++'s approach, and compares it with Rust and other languages.

### Aliasing

Aliasing is when the same memory can be reached two ways, or "aliased".

For example, `int &r = v[0];` means `r` and `v[0]` refer to the same
`int`; they are aliased. In and of itself, that is not a problem. Writing `v[0] = 7` changes `r`'s value, and `r` still points to a valid `int`.

But this is not always the case. You can imagine a scenario when one path frees, moves or destroys the memory the alias points to, and the alias is left pointing at freed memory.

For example, `v.push_back(3)` may move `v`'s elements to a bigger
buffer and free the old one, so `r` now points at freed memory and `r = 5` corrupts the heap.

Rust fixes this with global exclusivity guarantees through its type system.

### Exclusivity

Exclusivity is a way to rule this class of bugs out in the language itself: while a mutable reference to some memory exists, nothing else may read or write to that memory; it is *exclusively* owned by the single mutable reference. If nothing else can modify it, it can't be freed, and it's safe to read and write.

Rust enforces exclusivity through its type system. `&mut T` is a reference type that is exclusive by definition, and the compiler refuses any use of the memory that overlaps it. Swift enforces it too using `inout`.

But Safe C++ doesn't add a new reference type, so how can it be safe?

It uses a combination of rules, along with program analysis to draw conclusions and invariants about facts of the code. Many compiler warnings, like uninitialized variable warnings, come from dataflow analysis such as this.

Ownership is ordinary C++: every heap object has one owner (`std::unique_ptr`, `std::vector`, `std::string`, or a
struct holding them) that frees it in its destructor. Raw owning pointers and `delete` are refused, and so is using a
value after `std::move`. The rules below cover borrows from those owners.

The following four rules are enforced. When combined, they ensure temporal memory safety. Rule 1 keeps every access
visible, rule 2 checks every recipient of two borrows, and rules 3 and 4 follow each borrow and its lifetime:

1. **All memory access is explicit and analyzable.** A function can only reach memory through its arguments and globals whose memory
   is never freed or moved: constants, `std::atomic` numbers and `thread_local` numbers.
2. **A recipient gets exclusive access to anything it can write.** Two borrows handed to the same call, constructor,
   container or lambda can't overlap when one of them can write. The recipient never has to check whether its arguments
   overlap, because every place that passes it borrowed values enforces this.
3. **Borrows are invalidated when their memory may be freed or moved.** Dataflow analysis inside each function ends every borrow of memory that a call may free or move. For example, `push_back` invalidates every reference into the vector.
4. **Borrows carry the lifetimes of what they borrow from.** The result of
   `std::string_view first_word(const std::string &s)` can't outlive `s`. A struct holding views is a borrow too:
   `Entry e(a, b)` can't outlive `a` or `b`, and with lifetime annotations each field is tracked on its own. A change
   that frees the memory ends the borrow (rule 3).


Below, each rule is shown next to an equivalent Rust program, with both compilers' real output, and links to
the full program in the [Rust Playground](https://play.rust-lang.org) and in the
[Safe C++ playground](https://safe-c-project.github.io/playground/), so you can see both errors and edit the code.

## 1. All memory access is explicit and analyzable

Rule 2 only works if a function can't reach your object some way other than its arguments. So the other ways are
closed:

<!-- example: 1 -->
<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
static mut COUNTER: i32 = 0;
COUNTER += 1;
// error[E0133]: use of mutable static
// is unsafe

struct Holder<'a> { s: &'a str }
```

</td><td>

```cpp
int counter;
// error: a mutable global or static variable
// is not allowed in Safe C++
std::atomic<int> hits;   // ok

// a view class: constructor and methods
// say what it borrows
class [[gsl::Pointer]] Holder { ... };
```

</td></tr>
</table>

Try both: [Rust](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=use%20std%3A%3Async%3A%3Aatomic%3A%3A%7BAtomicI32%2C%20Ordering%7D%3B%0A%0Astatic%20mut%20COUNTER%3A%20i32%20%3D%200%3B%0Astatic%20HITS%3A%20AtomicI32%20%3D%20AtomicI32%3A%3Anew(0)%3B%0A%0Afn%20main()%20%7B%0A%20%20%20%20COUNTER%20%2B%3D%201%3B%20%2F%2F%20error%3A%20use%20of%20mutable%20static%20is%20unsafe%0A%20%20%20%20HITS.fetch_add(1%2C%20Ordering%3A%3ARelaxed)%3B%20%2F%2F%20fine%0A%7D%0A) · [Safe C++](https://safe-c-project.github.io/playground/#lang=cpp&code=d.TY0xCsMwEAT7e8VCmgQXTi0Z_0W2LsmBdALpRIrgvwcsAtlqimXmIrqnHhlLsJJlX4lEDXvpalw9_jbP4FpLdQjI3cKWGM9UtpAgDVoMIaXy5kjNonPDt4jaipdY86fhIcojkYPo9YYP4VebJk84v4MqW6-Ku6eDvg)

- Mutable globals and statics are refused, except `std::atomic` numbers, bools and enums.
- Raw pointer and reference fields are refused. A view class declares its lifetimes and is tracked as a borrow
  itself, like a Rust struct with a lifetime parameter.
- An object shared through `std::shared_ptr` can't be changed (use `std::shared_ptr<const T>`), where Rust needs
  `Rc<RefCell<T>>`.
- A thread gets only what it owns, or one exclusive borrow each through `safe::join`.

Why that's enough: a borrow can now live in only three places: a local in the function being checked, a return value tied to
its arguments (rule 4), or a view object that is itself a tracked borrow. None of them lets memory be reached
unseen.

### C++ this rule refuses

<!-- cpp-example: 1a -->
**Mutable global.** Any function can call `add` and reallocate `names` while its caller holds a reference into it, which then points at freed memory.

```cpp
std::vector<std::string> names;
void add(const std::string &n) { names.push_back(n); }
```

```text
example.cpp:4:26: error: a mutable global or static variable is not allowed in Safe C++; pass it as a parameter, make it const, or for a number, bool or enum shared across threads use std::atomic<T>
    4 | std::vector<std::string> names;
      |                          ^
```

<!-- cpp-example: 1b -->
**Pointer field.** `last` can outlive the string it points to with nothing at the use showing it, so a later `*last` reads freed memory.

```cpp
struct Cache { const std::string *last = nullptr; };
```

```text
example.cpp:3:35: error: a field holding a raw pointer, reference or view is not allowed in Safe C++; store an owning type (std::string, std::vector, std::unique_ptr, std::shared_ptr) or an index, or to keep the borrow, mark the class [[gsl::Pointer]] ([[clang::lifetime_params]] for several borrows) and give it a constructor taking what it borrows
    3 | struct Cache { const std::string *last = nullptr; };
      |                                   ^
```

## 2. A recipient gets exclusive access to anything it can write

<!-- example: 2 -->
<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
fn f(x: &mut i32, vec: &mut Vec<i32>);

f(&mut vec[0], &mut vec);
// error[E0499]: cannot borrow `vec` as
// mutable more than once at a time
```

</td><td>

```cpp
void f(int &x, std::vector<int> &vec);

f(vec[0], vec);
// error: an argument that overlaps a mutable
// reference argument is not allowed in
// Safe C++; pass the object once, or copy
// what the call needs first
```

</td></tr>
</table>

Try both: [Rust](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20f(x%3A%20%26mut%20i32%2C%20vec%3A%20%26mut%20Vec%3Ci32%3E)%20%7B%0A%20%20%20%20vec.push(*x)%3B%0A%20%20%20%20*x%20%3D%201%3B%0A%7D%0A%0Afn%20main()%20%7B%0A%20%20%20%20let%20mut%20vec%20%3D%20vec!%5B1%5D%3B%0A%20%20%20%20f(%26mut%20vec%5B0%5D%2C%20%26mut%20vec)%3B%20%2F%2F%20error%3A%20vec%5B0%5D%20overlaps%20vec%0A%7D%0A) · [Safe C++](https://safe-c-project.github.io/playground/#lang=cpp&code=d.Zc3LCoMwEIXh_TzFgYJEkFq33l6klKJxgqGaSIzBIr57Ed11OfPD-W7ayGHpGGVg6a2riYLVHZTQxiNaE8y-y_Mzltr4GlFgGWMjILC8T8vcv9tGfsQaF0CaYmy-GG1g-J7RLkqxw4rJauNnaOMtASsqZAXtRAczNtqIc_JPCyxRYcv2ggAlAsvn45Uc74tj56zLcQbYwG5opvm4CXDsF2eueHg_)

Each function is checked on its own, so inside `f` the compiler assumes `x` and `vec` are separate and lets `f` grow
`vec` while using `x`. Every caller is then checked to keep that promise. Calls, and values that hold several
borrows (below), are the only places Safe C++ enforces exclusivity, and at a call it gives the same answers as Rust:

| Code | Safe C++ | Rust |
|---|---|---|
| `g(x, x)`: two mutable references to one `int` | error | error |
| `h(x, x)`: a const and a mutable reference to one `int` | error | error |
| `c(x, x)`: two const references | ok | ok |
| `k(s, s.a)`: the whole struct, and one of its fields as mutable | error | error |
| `g(s.a, s.b)`: two different fields | ok | ok |
| `g(v[0], v[1])`: two elements of one array | error | error |
| `int &r = v[0]; v[1] = 7; r = 5;`: not a call | ok | error |

The array rows give the same answers for `std::vector`.

### Inside values

One argument can carry several borrows: a container of views is passed as one value. So the same check runs when
such a value is built. Each new view is compared with the ones already in it, and two may not overlap when one can
write into memory that can be freed. Example 2b below is one: a single argument holding two views, where writing
through one can free what the other points into.

The error is at the second `push_back`, where the overlap is created. A function that takes the container is checked
on its own, assuming the views it is given do not overlap where one can write, and every place that builds such a value keeps
that promise, the same way every caller keeps it for separate arguments. Views that cannot cause a free may overlap:
`std::span<int>` (nothing below an `int` can be freed), and read-only views such as `std::span<const Node>` and
`std::string_view`. The Lean model covers this case (values holding several borrows), and the generated nested-borrow
tests compare the compiler with the model on views of views at depth 2 and 3.

The recipients of several borrows are a closed list, each overlap-checked or refused: a call (its arguments and
what the object and each argument already hold), a braced aggregate, a constructor, including one the library runs
for you (`v.emplace_back(a, b)`, `std::optional<T>(std::in_place, a, b)`, `o.emplace(a, b)`), a lambda (a capture
that can write is refused, and a capture is compared with the call's arguments), a store of a view into a value that
already holds one, and a coroutine frame (it may hold only parameters that cannot write). The kind table in
`clang/include/clang/Sema/SafeCXXKinds.def` marks each of these `Merge`, and a new expression kind fails the build
until it is classified; one the checker does not follow is refused when it can hold a borrow.

Why that's enough: inside a callee, rules 3 and 4 are only sound if its parameters don't secretly share memory. This
rule is what makes that true, at every recipient two paths to the same memory can reach.

### Functions the library calls

<!-- example: 2c -->
<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
vs.iter().zip(vs.iter())
  .all(|(a, b)| { a[0] = b[0]; true })
// error[E0594]: cannot assign to `a[_]`,
// which is behind a `&` reference
```

</td><td>

```cpp
bool cmp(std::span<int> a,
         std::span<int> b) {
  a[0] = b[0]; return true;
}
std::equal(vs.begin(), vs.end(),
           vs.begin(), vs.end(), cmp);
// error: a function taking writable
// references handed to a library function
// is not allowed in Safe C++; the library
// may pass the same object twice
```

</td></tr>
</table>

Try both: [Rust](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20main()%20%7B%0A%20%20%20%20let%20mut%20x%20%3D%20%5B1%2C%202%5D%3B%0A%20%20%20%20let%20vs%20%3D%20vec!%5B%26mut%20x%5B..%5D%5D%3B%0A%20%20%20%20%2F%2F%20A%20closure%20given%20to%20an%20iterator%20adaptor%20gets%20shared%20references%2C%0A%20%20%20%20%2F%2F%20and%20zip%20may%20hand%20it%20the%20same%20element%20twice.%0A%20%20%20%20let%20same%20%3D%20vs.iter().zip(vs.iter()).all(%7C(a%2C%20b)%7C%20%7B%0A%20%20%20%20%20%20%20%20a%5B0%5D%20%3D%20b%5B0%5D%3B%20%2F%2F%20error%3A%20a%20is%20behind%20a%20%26%20reference%0A%20%20%20%20%20%20%20%20true%0A%20%20%20%20%7D)%3B%0A%20%20%20%20println!(%22%7B%7D%22%2C%20same)%3B%0A%7D%0A) · [Safe C++](https://safe-c-project.github.io/playground/#lang=cpp&code=d.bZDdboMwDIXv8xRH6g1IqHS7BMaLoGpKglWiQsLyA52qvvvkMq3dtDv72Mf-7J2xekw9oZHjyXkTh6kVux8xzNI-5wvp6HwrRFkixL6q6CPJEZP8xCBtDz3NiAMhyInAZsTVaNoL5dzI1ezu4kpjbGwhC_xRVI6rAGR3OOINqjscawF4islbRJ-oFjchjI2YpLHZ1s3ppWPD9aXA640t97kbcPN7R4slcMcS9nMKw7uS-pxdcpbKEuS989V2ijxTwOpNlGokLIbWUCMFeoLWzobIAO0D8_GabAl7RScGLXgf2f47-kfV05zzdV8)

When `std::sort` or `std::equal` calls your function, the library is the recipient of the two borrows, out of
sight. Instead,
a lambda or function passed to an algorithm, and operators like `<`, `==` and `=`, follow one contract:
- its reference and view parameters may be the same object;
- where the library stores its result back over an argument (`std::transform` in place, `std::accumulate`), the
  result can't borrow from the arguments;
- a `mutable` one keeps no view or iterator from one call to the next.

With `std::span<const int>` parameters, `cmp` compiles.

### C++ this rule refuses

<!-- cpp-example: 2a -->
**Two arguments alias.** `out` and `in` are the same string, so `push_back` may move the buffer the loop is reading: a use after free.

```cpp
void copy_into(std::string &out, const std::string &in) { for (char c : in) out.push_back(c); }

std::string s = std::string("abc");
copy_into(s, s);
```

```text
example.cpp:7:16: error: an argument that overlaps a mutable reference argument is not allowed in Safe C++; pass the object once, or copy what the call needs first
    7 |   copy_into(s, s);
      |                ^
```

<!-- cpp-example: 2b -->
**One argument aliases itself.** `walk` receives one argument, so checking arguments against each other can't catch that `reserve` frees the buffer `views[1]` points into. Safe C++ refuses the overlap where the second view enters the container, which is the recipient of both views.

```cpp
struct Node { std::vector<Node> children; int value = 42; };

// One argument, but views[1] points into memory views[0] can free.
void walk(std::span<std::span<Node>> views) {
  views[0][0].children.reserve(100);         // may free the buffer views[1] points into
  std::printf("%d\n", views[1][0].value);    // use after free
}

std::vector<Node> roots(1);
roots[0].children.resize(1);
std::vector<std::span<Node>> views;
views.push_back(std::span<Node>(roots));
views.push_back(std::span<Node>(roots[0].children));
walk(views);
```

```text
example.cpp:18:19: error: a view that overlaps one already in the container is not allowed in Safe C++; a function given the container may write through one view while it reads another; keep views that overlap in separate containers, or store indices
   18 |   views.push_back(std::span<Node>(roots[0].children));
      |                   ^
```

## 3. Borrows are invalidated when their memory may be freed or moved

<!-- example: 3 -->
<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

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

</td><td>

```cpp
std::vector<int> v = {1, 2};
int &r = v[0];
v[1] = 7;        // ok: can't move the buffer (errors in rust)
v.push_back(3);  // may free what r points into
r = 5;
// error: 'r' points into 'v', which a later
// call may move or free before 'r' is used
```

</td></tr>
</table>

Try both: [Rust](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=fn%20main()%20%7B%0A%20%20%20%20let%20mut%20v%20%3D%20vec!%5B1%2C%202%5D%3B%0A%20%20%20%20let%20r%20%3D%20%26mut%20v%5B0%5D%3B%0A%20%20%20%20v%5B1%5D%20%3D%207%3B%20%2F%2F%20error%3A%20Rust%20ends%20r%20at%20any%20other%20use%20of%20v%0A%20%20%20%20v.push(3)%3B%0A%20%20%20%20*r%20%3D%205%3B%0A%20%20%20%20println!(%22%7B%3A%3F%7D%22%2C%20v)%3B%0A%7D%0A) · [Safe C++](https://safe-c-project.github.io/playground/#lang=cpp&code=d.XY_dqgIxDITv-xQDgj8g_iLCruuLiBzqblaLbippWhHx3aVH8cJcJpP5ZnqO60tsCJtEtXrZGuNY0VnHwxEeBgjaFMX7uHGsWyRUeMzHWDxLA2R1X1Ah7Wb7vEi7-R4V1iU-M53CnwvcxKnjIyyDLtQRK2rLA0XnE0FPhENsW5JsMbnGcPo72Po8XI7Kf4vO3n-VEFy9Yw05hDdAjrH6ct9oEvFSQOACYqAGtlUSfAH5jTQKfwo8zQs)

Rust ends the borrow at any other use of `v`. Safe C++ ends it only at an operation that may free, move or destroy
what it points into: a non-const method on the object, or passing the object by non-const reference or pointer. A
const call ends nothing, and a field you didn't pass is untouched (`f(s.w)` leaves `s.v[0]` alone). A borrow is a
reference, pointer, iterator or view, tracked by path: a variable, then fields, then elements (`s.v[0]`).

A few container calls end only iterators, because the standard says they move and free no element: inserting into
`std::list`, `std::map`, `std::set` and the unordered containers, pushing at either end of a `std::deque`, and an
unordered `rehash`. A reference, pointer, span or string_view into an element stays alive across them.

Why that's enough: the only way a borrow can dangle is if its memory goes away. Writing an `int` through `v[1]` can't
make memory go away, so allowing it can't cause a memory error. Rust also refuses it to rule out data races. Safe C++
has separate thread rules for those (rule 1).

### C++ this rule refuses

<!-- cpp-example: 3a -->
**Growing a vector inside a loop over it.** `push_back` may move the buffer the loop is reading: a use after free.

```cpp
int main() {
  std::vector<int> v = {0, 1};
  for (int &x : v)
    if (x == 0)
      v.push_back(1);
}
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

<!-- cpp-example: 3b -->
**A view kept across a reallocation.** `+=` may move the string to a bigger buffer, so `first` points at freed memory.

```cpp
std::string s = std::string("hello");
std::string_view first = s;
s += " world, long enough to reallocate";
std::printf("%zu\n", first.size());
```

```text
example.cpp:7:28: error: 'first' points into 's', which a later call may move or free before 'first' is used
    7 |   std::string_view first = s;
      |                            ^
```

## 4. Borrows carry the lifetimes of what they borrow from

<!-- example: 4 -->
<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
fn pick<'a>(a: &'a str, _b: &str)
    -> &'a str { a }

fn dangles(kept: &str) -> &str {
    let tmp = String::from("tmp");
    pick(&tmp, kept)
}
// error[E0515]: cannot return value
// referencing local variable `tmp`
```

</td><td>

```cpp
std::string_view pick(const std::string &a,
                      const std::string &b) {
  return a;
}
std::string_view dangles(const std::string &kept) {
  std::string tmp = "tmp";
  return pick(tmp, kept);
}
// error: stack memory associated with local
// variable 'tmp' is returned
```

</td></tr>
</table>

Try both: [Rust](https://play.rust-lang.org/?version=stable&mode=debug&edition=2021&code=%2F%2F%20Rust%20needs%20a%20lifetime%20here%3A%20with%20two%20reference%20parameters%20it%20can't%0A%2F%2F%20tell%20which%20one%20the%20result%20borrows%20from.%20Remove%20%3C'a%3E%20and%20the%20'a%20marks%0A%2F%2F%20to%20see%20error%5BE0106%5D%3A%20missing%20lifetime%20specifier.%0Afn%20pick%3C'a%3E(a%3A%20%26'a%20str%2C%20_b%3A%20%26str)%20-%3E%20%26'a%20str%20%7B%0A%20%20%20%20a%0A%7D%0A%0Afn%20ok(kept%3A%20%26str)%20-%3E%20%26str%20%7B%0A%20%20%20%20let%20tmp%20%3D%20String%3A%3Afrom(%22tmp%22)%3B%0A%20%20%20%20pick(kept%2C%20%26tmp)%20%2F%2F%20fine%3A%20the%20result%20borrows%20only%20from%20kept%0A%7D%0A%0Afn%20dangles(kept%3A%20%26str)%20-%3E%20%26str%20%7B%0A%20%20%20%20let%20tmp%20%3D%20String%3A%3Afrom(%22tmp%22)%3B%0A%20%20%20%20pick(%26tmp%2C%20kept)%20%2F%2F%20error%3A%20the%20result%20borrows%20from%20tmp%0A%7D%0A%0Afn%20main()%20%7B%0A%20%20%20%20println!(%22%7B%7D%20%7B%7D%22%2C%20ok(%22a%22)%2C%20dangles(%22b%22))%3B%0A%7D%0A) · [Safe C++](https://safe-c-project.github.io/playground/#lang=cpp&code=d.tZFBTsMwEEX3PsVXKqFERM0-hR6hF6gqZCdusBrPRPaEqiDujhwKRDRix876Hv_3Rl45avqxtXiIEhx1W7X6lTy9OHveKlVV2DE0EYsWx1RDni0MtxcEK2OgCF0i8hQHG8deYDgEPkcw9RccA3votYrS1vWsG4NrTnnDFAWzO9zpEgupKfCmcGVCb9S7uq3kxcKTHQT7fdNr6uq6d0crzlvDI7WHw2ftfF78gEdk4ods80OcbFNTmQaKDVBVODqy9d-bpyeLrq2mrrfxf4XFD-WkcBW2IXBYNJ5kxQ_J1ZHAa0f5LUsnks5KmHQwcyCfcl2so3u1eYH77_3MV5a-7AM)

Without `<'a>`, Rust refuses `pick` itself (`error[E0106]: missing lifetime specifier`): with two reference
parameters it can't tell which one the result borrows from. In Safe C++, a function whose body is in the same file
has that worked out from the body, so `pick` needs no annotation, and `pick(kept, tmp)` returning a borrow of `kept`
compiles in both. For a declaration with no body, the result is assumed to borrow from every reference argument, which
can refuse valid code but never accepts a dangling one. `[[clang::lifetimebound]]` narrows it, like `'a` does.

<!-- example: 4b -->

Why that's enough: after the call, the caller tracks the result as a borrow of those arguments, so rule 3 applies to
it in the caller as if it had been written there.

### Writing lifetimes yourself

Most code needs no annotations, because lifetimes are worked out from function bodies. When a body is in another file,
or a class holds several borrows that should be tracked separately, Safe C++ has lifetime annotations that say the
same thing as Rust's lifetime parameters. A struct holding two borrows, and a function that fills it, in Rust:

```rust
struct Entry<'k, 'v> { k: &'k str, v: &'v str }

fn make<'a, 'b>(a: &'a str, b: &'b str) -> Entry<'a, 'b>;
```

In Safe C++ the struct names its lifetimes with `[[clang::lifetime_params(key, val)]]`, each field says which one it
has with `[[clang::lifetime(key)]]`, and `[[clang::lifetimes(key = a, val = b)]]` on `make` says which argument fills
which. Each field is then tracked on its own: example 4c below returns one field and is refused for the other.
`[[clang::lifetimebound]]` is the shorter form for a single parameter:
`std::string_view first(const std::string &s [[clang::lifetimebound]]);`.

A function that stores a borrow from one argument into another needs Rust's outlives bound:

```rust
fn push<'out, 's>(out: &mut Vec<&'out str>, s: &'s str) where 's: 'out {
    out.push(s);
}
```

In Safe C++ that is `[[clang::lifetime_capture_by(out)]]` on the parameter being stored, as in example 4d below.

The body may store into `out` only borrows of the parameters marked for it (or of statics); storing anything else is
an error, as is a missing bound in Rust. After `push(v, a)`, `v` borrows `a`, so `a` going out of scope, `a.clear()`
or `a = ...` before `v` is used again is an error. Without the attribute a non-const reference to a container of views
is not allowed as a parameter.

### C++ this rule refuses

<!-- cpp-example: 4a -->
**Returning a view of a local.** `g` is destroyed when `greeting` returns, so the caller gets a view of freed stack memory.

```cpp
std::string_view greeting() { std::string g = std::string("hi"); return g; }
```

```text
example.cpp:4:73: error: stack memory associated with local variable 'g' is returned [-Werror,-Wlifetime-safety-return-stack-addr]
    4 | std::string_view greeting() { std::string g = std::string("hi"); return g; }
      |                                                                         ^
```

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

<!-- cpp-example: 4d -->
**A parameter stored in another.** The annotation says `s` is stored in `out`, so every call is checked to make sure what it stores outlives the vector.

```cpp
// s is stored in out, so s must outlive out.
void keep(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}

int main() {
  std::string kept = std::string("kept name");
  std::vector<std::string_view> names;
  keep(names, kept);                  // ok: kept outlives names
  {
    std::string tmp = std::string("temporary name");
    keep(names, tmp);                 // error: names outlives tmp
  }
  std::printf("%zu\n", names.size());
}
```

```text
example.cpp:18:17: error: local variable 'tmp' does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
   18 |     keep(names, tmp);                 // error: names outlives tmp
      |                 ^~~
```

## Summary

Each rule covers a gap the others leave: memory reached outside the arguments, overlap at every recipient,
borrows within a function, and borrows across returns.

| Rule | Same in both | Where Safe C++ accepts more | Where Rust accepts more |
|---|---|---|---|
| 1. All memory access is explicit and analyzable | mutable globals refused, atomics allowed | | a struct holding a reference is one line (`Holder<'a>`); Safe C++ needs a view class with a constructor and a method |
| 2. A recipient gets exclusive access to anything it can write | same answers for every case in the table; a callback can't write through what it's handed | | |
| 3. Borrows are invalidated when their memory may be freed or moved | using a reference after `push_back` is refused | writing another element while holding a reference (`v[1] = 7`); inserting into a list or map | |
| 4. Borrows carry the lifetimes of what they borrow from | returning a borrow of a local is refused | no lifetime to write when the body is in the same file | a declaration in another file names in its signature the argument it borrows from; Safe C++ assumes all of them unless marked `[[clang::lifetimebound]]` |

## Irregular library APIs

The standard library does not follow one convention. Some iterator pairs must come from the same container, a returned
reference is tied to only some arguments, and `map::insert(hint, value)` needs a hint from that same map. A checker
that assumes one convention needs annotations wherever an API breaks it. Safe C++ handles each kind without
annotations in your code:

| Code | Safe C++ | How |
|---|---|---|
| `std::find(a.begin(), b.end(), x)` | refused | the ends of a range must come from one container, checked at the call |
| `std::all_of(a.begin(), a.end(), p)` | accepted | |
| `int &r = m.at(std::string("k"));` | accepted | the result is tied to `m` only, worked out from the body |
| `const int &r = std::max(a, 2);` | refused | the result may point into the temporary `2` |
| `m.insert(n.begin(), {1, 2})` | refused | the hint must come from `m` |
| `auto it = m.find(k);` | refused | map iterators are not bounds checked; use `at()`, `contains()` or a range-for loop |
| `f(vec[0], vec[1])` with `const int &` parameters | accepted | the mutable `operator[]` is chosen, but it frees nothing, and both parameters are `const` |

Which standard library calls may free or move memory is known to the compiler, the way Rust's standard library says
it with `&mut self`. Facts about other library types, such as which ones are views or may cross threads, live in an
[API notes](https://clang.llvm.org/docs/APINotes.html) file next to the library's headers, written once for the library.
Code that calls it is not annotated. A declaration whose body the compiler cannot see is assumed to return a borrow of
every argument, unless it is marked `[[clang::lifetimebound]]`.

## What this relies on

These rules hold because Safe C++ is a subset of C++. Each construct it refuses is either a way for a borrow to hide
from the analysis or a way to break a promise the rules depend on:

- **References or pointers stored in fields.** The analysis follows borrows held in variables. One stored inside an
  object could outlive what it points into without any variable showing it. Use a view class, which is itself tracked
  as a borrow.
- **Mutable globals.** Any function can reach a global without it being passed in, so a call could free what the caller
  borrowed from it, and rule 2 would never see the overlap. `std::atomic` and `thread_local` numbers are allowed: a write changes the number but never frees or moves its memory.
- **`const_cast` and `mutable`.** Rule 2 lets two `const` arguments overlap, and a `const` method call never ends a
  borrow. Both depend on `const` really meaning nothing is written.
- **Unions, `reinterpret_cast` and C casts.** They let the same bytes be read as another type, for example an integer
  as a pointer, which no borrow tracking can follow. This is also why C++'s strict aliasing rule, about reading an
  object through a pointer of another type, never comes up.
- **Hand-written copy and move assignment.** The standard library may assign an object to itself, and a hand-written
  operator that frees before it copies then reads freed memory. `= default` is always correct.

C++ is mutable by default and Rust is immutable by default: a Rust reference can only write if it says `&mut`, while a
C++ reference can write unless it says `const`. Rule 2 depends on `const`: two `const` arguments may overlap,
and library callbacks must take `const` parameters. A missing `const` makes Safe C++ treat an argument as writing, so
it causes a refusal, never a hole. `const` is also shallow on views: a `const std::span<Node>` still gives a writable
`Node &`. What counts is the element type, as in `std::span<const Node>`, which behaves like Rust's `&[Node]`.

Each function is checked on its own, using what is known about the functions it calls, the same way Rust checks against
signatures. Bounds checks come from hardened libc++, and data races are ruled out by the
[thread rules](safe-cxx-rules.md#threads). The full list is in [Safe C++ rules](safe-cxx-rules.md).

## Why the rules add up

The core rules are modeled in Lean in [safe-c-lean](../safe-c-lean/SafeCxx), and the theorem `program_sound` proves
them sound together: a program whose functions all pass the checker never uses memory that was freed or moved. The
proof is by induction on call depth. Each function is proved sound assuming its caller kept its promises (an argument
that can write overlaps no other argument, and borrows stay alive for the call), and every call the checker accepts
is proved to keep those promises for the callee. So soundness holds function by function, and the induction carries
it across every call.

The proof covers rules 2 and 3, the rule for values holding several views, range-for loops, and a lambda passed
straight to an algorithm. These are checked by tests instead (thousands of generated programs, with ASan
deciding which ones are real bugs):

- returned borrows (rule 4) and view classes,
- the explicit-access rules (rule 1): globals, `shared_ptr`, threads,
- the callback contract (rule 2),
- branches and loops other than range-for.

The model was also written from the rules, not from the compiler source, so it proves the rules are sound,
not that the compiler implements them exactly. It assumes the standard library does what its specification says.

## What it refuses

When the checker can't prove a program safe, it refuses it, so some safe programs are refused. That comes with
soundness without lifetime annotations: Rust asks you to write lifetimes up front and accepts more, while Safe C++
infers them and refuses when inference isn't enough. Common cases:

- a class holding two borrows that die at different times (needs `[[clang::lifetime_params]]` or a rewrite),
- a function declared in another file that returns a borrow from one of two arguments (needs
  `[[clang::lifetimebound]]`),
- a writable reference parameter in a function the standard library calls (take it by value or by const reference).

Every refusal names a rewrite. The ones we know of are listed in
[known over-strict refusals](safe-cxx-rules.md#known-over-strict-refusals), and the generated tests count the rest
(349 of the 2,840 library-member programs today), so each change that loosens a rule shows up as a number.

Two mutable references to the same `int` (`int &a = v[0]; int &b = v[0];`) are allowed, since writing an `int` can't
free anything. It can still be a logic bug, as in any C++. Clang doesn't assume C++ references don't alias, so it
can't miscompile it.

## Other languages that work this way

Safe C++ doesn't make exclusivity a property of a reference type, as Rust's `&mut` does. It ends borrows at
operations that may free memory and checks exclusivity at calls. Other languages do the same:

- **Swift** enforces exclusive access to memory ([SE-0176](https://github.com/swiftlang/swift-evolution/blob/main/proposals/0176-enforce-exclusive-access-to-memory.md))
  on accesses, mostly at `inout` arguments, with no lifetime annotations in ordinary code. `swap(&a[0], &a[1])` is
  refused at the call, as rule 2 refuses `g(v[0], v[1])`.
- **Hylo** (formerly Val) uses mutable value semantics: references aren't first-class values, a borrow is tied to a call or a scope,
  and `inout` arguments must not overlap. There are no lifetime annotations.
- **SPARK** (Ada) checks at every call that a parameter that can be written doesn't alias another parameter, and its
  pointer ownership rules borrow by scope without lifetime annotations.
- **Fortran** has forbidden a call from passing the same memory to two dummy arguments when one is written, since
  Fortran 77, but compilers don't check it. Rule 2 is that rule, checked.

C++ differs from these in having references, pointers, iterators and views as ordinary values. That's why Safe C++
adds dataflow tracking inside each function (rule 3), and why it restricts where a borrow can be stored (rule 1).

## Safe C

Safe C uses the same idea, written in terms of owners. Any pointer that isn't `_Owned` is a borrow, and freeing or
replacing what an object owns ends every borrow into it. At a call, two arguments can't reach the same owner if the
call may change one:

```c
struct Buf { int *_Owned _Nullable data; };
void grow(struct Buf *b, int *x);

grow(b, b->data);
// error: two arguments of 'grow' reach the same owner and it may change one; make that parameter 'const', or pass a copy
```

Safe C also refuses `restrict`, since it declares that nothing else reaches the memory and nothing checks it.

Safe C's rules are modeled in Lean too, in [safe-c-lean](../safe-c-lean), with the same limit: the model was written from the rules, not from the compiler source.
