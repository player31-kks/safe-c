# Exclusivity and aliasing

How Safe C and Safe C++ stop aliasing bugs without a new reference type, rule by rule next to Rust.

Aliasing is when the same memory can be reached two ways. After `int &r = v[0];`, `r` and `v[0]` refer to the same `int`.
That alone is fine. Writing `v[0] = 7` changes what `r` reads, and `r` still points at a live `int`.

It becomes a memory bug when one of them frees, moves or destroys the memory the other points into. `v.push_back(3)` may
move `v`'s elements to a bigger buffer and free the old one, so `r` now points at freed memory and `r = 5` corrupts
the heap. The same happens with `v.clear()`, `p.reset()` on a `unique_ptr`, or `opt = std::nullopt`.

Rust's answer is exclusivity: while a mutable reference exists, nothing else may use that memory. Safe C++ gets the
same guarantee from five rules that need no new reference type. Each one below is shown next to the Rust program
that does the same job, with both compilers' real output.

## 1. A borrow ends when its source may be freed or moved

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
v[1] = 7;        // ok: can't move the buffer
v.push_back(3);  // may free what r points into
r = 5;
// error: 'r' points into 'v', which a later
// call may move or free before 'r' is used
```

</td></tr>
</table>

Rust ends the borrow at any other use of `v`. Safe C++ ends it only at an operation that may free, move or destroy
what it points into: a non-const method on the object, or passing the object by non-const reference or pointer. A
const call ends nothing, and a field you didn't pass is untouched (`f(s.w)` leaves `s.v[0]` alone). A borrow is a
reference, pointer, iterator or view, tracked by path: a variable, then fields, then elements (`s.v[0]`).

A few container calls end only iterators, because the standard says they move and free no element: inserting into
`std::list`, `std::map`, `std::set` and the unordered containers, pushing at either end of a `std::deque`, and an
unordered `rehash`. A reference, pointer, span or string_view into an element stays alive across them.

Why that's enough: the only way a borrow can dangle is if its memory goes away. Writing an `int` through `v[1]` can't
make memory go away, so allowing it can't cause a memory error. Rust also refuses it to rule out data races. Safe C++
has separate thread rules for those (rule 4).

## 2. A borrow returned from a call is tied to its arguments

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
fn first<'a>(v: &'a mut Vec<i32>)
    -> &'a mut i32 { &mut v[0] }

let r = first(&mut v);
v.push(2);
*r = 5;
// error[E0499]: cannot borrow `v` as
// mutable more than once at a time
```

</td><td>

```cpp
int &first(std::vector<int> &v
           [[clang::lifetimebound]]) {
  return v[0];
}
int &r = first(v);
v.push_back(2);
r = 5;
// error: 'r' points into 'v', which a later
// call may move or free before 'r' is used
```

</td></tr>
</table>

Rust needs `'a` in every such signature. In Safe C++, a function whose body is in the same file has it worked out
from the body. For a declaration with no body, the result is assumed to borrow from every reference argument, which
can refuse valid code but never accepts a dangling one. `[[clang::lifetimebound]]` narrows it, like `'a` does.

Why that's enough: after the call, the caller tracks the result as a borrow of those arguments, so rule 1 applies to
it in the caller as if it had been written there.

## 3. At a call, arguments can't overlap a mutable one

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

Each function is checked on its own, so inside `f` the compiler assumes `x` and `vec` are separate and lets `f` grow
`vec` while using `x`. Every caller is then checked to keep that promise. This is the one place Safe C++ enforces
exclusivity, and it gives the same answers as Rust at a call:

| Code | Safe C++ | Rust |
|---|---|---|
| `g(x, x)`: two mutable references to one `int` | error | error |
| `h(x, x)`: a const and a mutable reference to one `int` | error | error |
| `c(x, x)`: two const references | ok | ok |
| `k(s, s.a)`: the whole struct, and one of its fields as mutable | error | error |
| `g(s.a, s.b)`: two different fields | ok | ok |
| `g(v[0], v[1])`: two elements of one array | error | error |
| `int &r = v[0]; v[1] = 7; r = 5;`: not a call | ok | error |

The array rows give the same answers for `std::vector`. A container of views counts as everything its elements
borrow, and a value can't hold two views where one can write into what the other covers (a `std::vector` holding
`std::span<Node>` over `r` and over `r[0].children`). Read-only views (`std::span<const T>`, `std::string_view`) may
overlap.

Why that's enough: inside a callee, rules 1 and 2 are only sound if its parameters don't secretly share memory. Rule
3 is what makes that true, at the one place two paths to the same memory can meet.

## 4. No other way into your object

Rule 3 only works if a function can't reach your object some way other than its arguments. So the other ways are
closed:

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

- Mutable globals and statics are refused, except `std::atomic` numbers, bools and enums.
- Raw pointer and reference fields are refused. A view class declares its lifetimes and is tracked as a borrow
  itself, like a Rust struct with a lifetime parameter.
- An object shared through `std::shared_ptr` can't be changed (use `std::shared_ptr<const T>`), where Rust needs
  `Rc<RefCell<T>>`.
- A thread gets only what it owns, or one exclusive borrow each through `safe::join`.

Why that's enough: a borrow can now live in only three places: a local in the function being checked, a return value tied to
its arguments (rule 2), or a view object that is itself a tracked borrow. None of them lets memory be reached
unseen.

## 5. Functions the library calls back into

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

When `std::sort` or `std::equal` calls your function, there is no checked call site, so rule 3 can't apply. Instead,
a lambda or function passed to an algorithm, and operators like `<`, `==` and `=`, follow one contract:
- its reference and view parameters may be the same object;
- where the library stores its result back over an argument (`std::transform` in place, `std::accumulate`), the
  result can't borrow from the arguments;
- a `mutable` one keeps no view or iterator from one call to the next.

With `std::span<const int>` parameters, `cmp` compiles.

## Why the rules add up

The core rules are modeled in Lean in [safe-c-lean](../safe-c-lean/SafeCxx), and the theorem `program_sound` proves
them sound together: a program whose functions all pass the checker never uses memory that was freed or moved. The
proof is by induction on call depth. Each function is proved sound assuming its caller kept its promises (an argument
that can write overlaps no other argument, and borrows stay alive for the call), and every call the checker accepts
is proved to keep those promises for the callee. So soundness holds function by function, and the induction carries
it across every call.

The proof covers rules 1 and 3, the rule for values holding several views, range-for loops, and a lambda passed
straight to an algorithm. These are checked by tests instead (thousands of generated programs, with ASan
deciding which ones are real bugs):

- returned borrows (rule 2) and view classes,
- the "no other way in" rules (rule 4): globals, `shared_ptr`, threads,
- the callback contract (rule 5),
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
  refused at the call, as rule 3 refuses `g(v[0], v[1])`.
- **Hylo** (formerly Val) uses mutable value semantics: references aren't first-class values, a borrow is tied to a call or a scope,
  and `inout` arguments must not overlap. There are no lifetime annotations.
- **SPARK** (Ada) checks at every call that a parameter that can be written doesn't alias another parameter, and its
  pointer ownership rules borrow by scope without lifetime annotations.
- **Fortran** has forbidden a call from passing the same memory to two dummy arguments when one is written, since
  Fortran 77, but compilers don't check it. Rule 3 is that rule, checked.

C++ differs from these in having references, pointers, iterators and views as ordinary values. That's why Safe C++
adds dataflow tracking inside each function (rule 1), and why it restricts where a borrow can be stored (rule 4).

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
