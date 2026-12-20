# Safe C++: what is refused, and what to write instead

[Back to the Safe C++ guide](safe-cxx.md)

| Refused | Write instead |
|---|---|
| `new`, `delete`, raw memory functions | `std::make_unique`, `std::make_shared`, a container |
| `reinterpret_cast`, `const_cast`, C casts, `static_cast` down a hierarchy (except a socket address, below) | `dynamic_cast`, `std::bit_cast` between integers (not `bool`), `std::byte`, `float`, `double` and arrays of those |
| Pointer arithmetic, `&x`, indexing a raw pointer or C array (except reading a const table, and the socket and argv forms, below) | references, `std::array`, `std::vector`, `std::span` |
| Unions, `mutable` | `std::variant`; const methods that change nothing |
| A field that holds a borrow; a container of references or iterators (`optional<int&>`), a map or set of views, or a container of containers of views | an owning type, a view class, or one of the containers of views below |
| A lambda that captures by reference and can outlive the call | capture by value, pass it to a standard algorithm, or keep it in a local that is only called |
| Changing an object through `std::shared_ptr<T>` | `std::shared_ptr<const T>`, or a single owner |
| Stepping a map, set, list or deque iterator by hand | `at()`, `contains()`, range-for, a standard algorithm |
| An iterator range other than `X.begin(), X.end()` | the `std::ranges` form with the whole container, or `std::span(v).subspan(i, n)` |
| A class of our own given to a library function (`std::ranges::sort(s)`), unless each of its `begin`, `end`, `size`, `data` (and `c`, `r`, `s` forms, `empty`) is `return v_.begin();` on one standard container field, with no base, friend or free function of those names | pass the container member it ranges over |
| `*p` or `p->` on a local `std::unique_ptr`, `std::shared_ptr` or `std::optional` that may be null, or a local `std::expected` or `safe::result` that may hold an error (one from a call, `std::unexpected` or `safe::fail`, or an unchecked copy). A local `std::optional` may be empty when it is default-constructed, built from `std::nullopt`, returned by a call other than `std::make_optional`, or copied from one that may be; the check applies wherever `*o` appears (`for (int i : *o)`, `(*o).size()`) | check it first (`if (e)`, `if (!e) return ...;`, `e.has_value()`), or `e.value()`, which throws on an error |
| `std::move` of a `std::unique_ptr` or `std::shared_ptr` that stays reachable after the move: a member not declared `_Nullable` (outside a move constructor or `&&` method of its class), an element reached through a reference a call returns (`v[i]`, `v.at(i)`, `v.front()`, `v.back()`, `*it`, `std::get<0>(t)`, an accessor), or a member of a std class (`p.first`). A function whose return type is declared `_Nullable` may be moved from. Elements with no null state (`int`, `std::string`, a container) may be moved | `std::exchange(v[i], std::make_unique<T>(...))` to take it and put a new value in, or hold `std::optional` elements and check them before use |
| Mutable globals and statics, except a `thread_local` number or enum defined in the file; C varargs, `std::exit` | a parameter, a variadic template, returning from `main` or `std::_Exit` |
| A coroutine whose promise is not from a trusted header, `std::coroutine_handle`; a coroutine lambda with captures; a coroutine parameter it can write through (a non-const reference or writable view, except a reference to a class API notes declare `shareable`) or a non-const member coroutine; `co_yield` or `co_return` of a reference, view or iterator | `safe::generator<T>` from `<safe/generator.hpp>`, whose result borrows every reference, view or iterator parameter and `*this`; parameters instead of captures; const references, read-only views or values; `T&` when `T` is `shareable` in API notes (its non-const members are claimed safe while others hold borrows of it, as Rust takes `&T` for a `Sync` `T`) |
| `co_await` of anything but a task (a user-written awaiter, or one not from a trusted header); a `co_await` whose result is a reference, pointer or view, unless the awaiter is a view class and the result a reference or view (then it borrows what the awaiter borrows: `auto lk = co_await m->scoped_lock();` borrows the mutex); a lock guard (`std::lock_guard`, `unique_lock`, `scoped_lock`, `shared_lock`, a `safe::guarded` or `safe::synchronized` guard) alive across `co_await`; a value that is not safe to send to another thread alive across `co_await`: a variable in scope, a temporary or an operand of the same expression (a view or iterator, `std::shared_ptr<T>` of non-const `T`, a reference to an object several threads may not read at once, the iterators of a range-for whose body awaits); a task parameter, or `*this` of a member task, like that | `safe::task<T>` from `<safe/task.hpp>`, run with `safe::sync_wait`: its result borrows every reference parameter and `*this` like a generator, and a suspension doesn't end any borrow; end the guard's scope before the `co_await`; owned values or const references; an index loop over a const container |
| A constant library global that holds a raw pointer, reference, view, iterator or `std::function` anywhere in its type | take the object as a parameter |
| Changing `argv`, `argc` or `argv[i]`, calling `main` | copy what you need into a `std::string` or a local variable |
| A raw pointer and a length given to a library function (`read(fd, p, n)`), except `x.data(), x.size()` of one buffer given to a std stream method (below); any pointer given to POSIX I/O (`send`, `recv`, `bind`, `poll` ...) | the `safe::` wrappers in `<safe/fd.hpp>`: `safe::recv(fd, buf)`; a container's `data()` and `size()` in one stream call |
| `std::getenv` outside an `if` condition variable; `setenv`, `putenv`, `unsetenv` | `if (const char *v = std::getenv("NAME")) { ... }` |
| A `std::filesystem::directory_iterator` other than as a range-for range | `for (const auto &e : std::filesystem::directory_iterator(dir))` |
| A `std::function` or `std::any` holding a borrow | capture or store by value |
| A borrow taken inside a `try` block (nested blocks and inner `try` statements included) used in one of its handlers, or after the `try` on the handler path. Entering a handler ends every such borrow whatever it points to, because the unwind may have destroyed it; borrows of a reference parameter's target or of `*this` stay, since the caller owns them | take the borrow before the `try`, or again in the handler |
| `iter_swap` or `iter_move` of our own; a `swap` whose parameters (and object, for a member) could name one object: two of one type, base and derived, a template, or any taken by value or const reference | the standard `std::swap`, or a swap of another type by non-const reference (`void Binary::swap(std::vector<char>& r)`) |
| A parameter that is a non-const reference to a pointer, view or iterator. A forwarding reference (`OutputIt&& out`) deduced as one is allowed when the function only reads it: copies it, calls const methods, or passes it by value, by const reference or to another such parameter | return the new view or iterator |

Each error message gives the replacement, so most fixes follow from the message alone.

A default argument runs in every call that leaves it out, so it is held to the same rules as a function body,
also on an `__unsafe` function; a template's default argument is checked for each instantiation.

## C strings

`std::string`, `std::string_view` and streams take a raw `const char*` only when it is a string literal, a
`std::string`'s `c_str()`, or a variable with static storage initialized from a string literal: a pointer to
const that is itself const (`const char* const kMsg = "bad file";`, with or without `constexpr`) or a `constexpr`
char array (`constexpr char kMsg[] = "bad file";`), at namespace scope, as a static member or as a static local. A
static member needs its initializer where it is declared (`inline static const char* const`), not in a later
definition. A const char array of any storage initialized from a string literal (`const char buf[] = "hi";`, also a
local) is a C string when named directly; a view of a local one may not outlive it. `std::source_location`'s
`file_name()` and `function_name()` are C strings too. Refused: a pointer that is not itself const (`const char* k`
can be set to anything later), a pointer variable a local array decayed to, an array that is not const or was built
from a braced list (it may have no terminator), and any other initializer (`static const char* const k = s.c_str();`).
A string literal may also go through the library to one `std::string` element when it is that element's only
argument: `std::pair<std::string, std::string>{"a", "b"}`, `std::optional<std::string>{"a"}`, `v.emplace_back("a")`,
`v.emplace(pos, "a")` and `m.try_emplace(k, "b")`. Two literals for one element (`v.emplace_back("a", "b")`) stay
refused: that is `std::string(first, last)` over two unrelated arrays.

An array of known bound, such as a parameter `const char (&s)[N]`, carries its size in its type. `std::span(s)` and
`std::span<const char, N>(s)` view all of it, and `std::string_view(s, n)` is allowed when `n` is a constant no larger
than `N` (`N - 1` leaves out the terminator; in a template, the check is made for each `N`). A length known only at run
time, a span built from a pointer and a count, or a plain pointer is refused.

## Files, arguments, environment and networking

**Arguments.** `main(int argc, char **argv)` reads its arguments as `argv[i]` (checked against `argc` when it runs),
as `std::vector<std::string> args(argv, argv + argc);` (or `std::vector<std::string_view>`), or as a span,
`std::span<char *> a(argv, argc);` or `std::span(argv, argc)`. The operands must be main's own `argv` and `argc`,
and main must only read them: no assignment, no `++`, no non-const reference or address of either. `argv[i]` is
only read, never assigned. A span of argv is read as `a[i]`, `a.size()`, `a.empty()` or in a range-for whose
variable is a value or a const reference (`for (std::string_view s : std::span(argv, argc))`); its elements are C
strings. Calling `main` is refused.

**Environment.** `std::getenv` is allowed only as the initializer of an `if` condition variable that is only read,
and used only in the first branch, where it is a C string:

```cpp
std::string home;
if (const char *h = std::getenv("HOME"))
  home = h;
```

`setenv`, `putenv` and `unsetenv` are refused, so the string lives as long as the program.

**Files.** `std::ifstream`, `std::ofstream`, `std::fstream` and the string streams, built from a `std::string`, a C
string or a `std::filesystem::path`; `is_open`, `close`, `good`, `fail`, `eof`, `<<`, `>>` and `std::getline` into a
`std::string`. `rdbuf()` given to another stream is refused. A stream is owned by one thread: it may be moved into a
`std::jthread`, not shared with one.

```cpp
std::ifstream in(args[1]);
std::string line;
while (std::getline(in, line)) ++lines;
```

**`std::filesystem`.** `path` (`/`, `string()`, `filename()`, `extension()`, `parent_path()`), `exists`,
`is_directory`, `is_regular_file`, `file_size`, `create_directory`, `create_directories`, `remove`, `remove_all`,
`rename`, `copy_file`, `temp_directory_path`, with or without a `std::error_code&`. A `directory_iterator` or
`recursive_directory_iterator` is used only as a range-for range; anything else (`++it`, `*it`, a copy) is refused,
since `++` overwrites the entry `*it` refers to and `*it` at the end is not checked. A view of an entry may not
outlive its loop iteration.

```cpp
for (const auto &e : std::filesystem::directory_iterator(dir))
  names.push_back(e.path().filename().string());
```

**Sockets and descriptors.** In checked code, POSIX I/O can't take a raw pointer. Use the
[safe-cxx-std](#support-headers-safe-cxx-std) wrappers (`safe::send(fd, buf)`, `safe::bind(fd, addr)`,
`safe::poll(entries, timeout)` ...): they take a `safe::unique_fd`, a buffer and a `safe::address`, so no
pointer or length appears in checked code. A pointer given to `send`, `recv`, `read`, `write`, `poll`, `bind`,
`connect`, `accept`, `setsockopt`, `getsockopt`, `getpeername`, `getsockname`, `inet_pton` or `inet_ntop` is refused,
and the error names the wrapper:

```cpp
std::vector<char> buf(4096);
ssize_t n = recv(fd, buf.data(), buf.size(), 0);
// error: raw pointer passed to 'recv'; it reads or writes through the pointer with no bounds check [SCX0029]
// note: use safe::recv from <safe/fd.hpp> instead
auto m = safe::recv(conn, buf); // safe::result<std::size_t>
```

**Raw bytes.** A std stream method that takes a pointer and a length (`read`, `write`, `readsome`, `get`,
`getline`) accepts exactly `x.data(), x.size()` of one `std::vector`, `std::array`, `std::string` or `std::span`
variable `x` of bytes (`char`, `unsigned char`, `std::byte`), when no other argument has a side effect or names `x`.
A different length, another buffer's `size()`, or a pointer kept from an earlier `data()` is refused.

```cpp
std::string s(n, '\0');
in.read(s.data(), s.size());
```

**Without pointers.** `socket`, `listen`, `accept(fd, nullptr, nullptr)`, `shutdown`, `htons`, `htonl`, `ntohs`,
`ntohl`, `fcntl(fd, F_GETFL)` and `fcntl(fd, F_SETFL, flags)` stay allowed. `FILE *` and `fopen` stay refused; use
the streams. `close(int)` is refused: a descriptor is a number any copy keeps, and after a close it names whatever
`open` or `accept` reuses it for. Hold descriptors in `safe::unique_fd`
([safe-cxx-std](#support-headers-safe-cxx-std)), which closes once; one from a raw `socket` stays open until the
program exits.

`signal(SIGPIPE, SIG_IGN);` as a statement, and no other `signal` (a handler runs in the middle of any code).
`errno` may be read and set, and `std::generic_category().message(e)` or `std::system_category().message(e)` gives its
text (`std::strerror` stays refused: it may return a buffer other threads overwrite). `std::print` and `std::println`
take `stdout` or `stderr` first, and `fflush` takes only those two. `getaddrinfo` is not listed: its result is a linked
list of raw pointers. `safe::resolve` ([safe-cxx-std](#support-headers-safe-cxx-std)) walks it and returns the
addresses by value; or walk it in an `__unsafe` function of your own that returns owned values.

## Const tables

A const array of numbers with static storage and a known bound may be read by index, named directly:
`static constexpr char hexDigits[] = "0123456789abcdef"; ... hexDigits[v & 0xf]`, at namespace scope, as a static
member or as a static local. A constant index must be inside the array; a run-time index is checked when it runs, and
one outside the array stops the program. Refused: a local array, an array that is not const, an array of pointers or
of rows (`grid[i][j]`), a pointer the array decayed to, and an array whose bound is not known where it is read
(`extern const char k[];`).

A const table may also point at other const tables, as generated Unicode tables do:
`static const URange16 Greek[] = {...}; const UGroup groups[] = {{"Greek", Greek, 2}};`, with `UGroup` a view class.
This is Rust's `static` holding `&'static` borrows. Each pointer or reference in it, after the compiler has built the
value, must be null or point inside a string literal or inside another such table: const all the way down (no
`mutable` field), not volatile, not `thread_local`, built at compile time, with its definition visible. A declaration alone (`extern const UGroup groups[];`) stays refused, since its definition may be in a file that is not checked. The initializer
gets the checks a function body gets, except that braced lists may build view classes. A table of structs is then read
by row like a table of numbers (`groups[i].n`), and a pointer field is read through a method of the view class. Indexing
the pointer field (`g.r16[j]`) stays refused: the compiler does not know that the count beside it is the pointee's
length, so a `std::span` over the pair is built in an `__unsafe` method marked `[[clang::lifetimebound]]`. Refused: a pointer to a mutable, volatile,
local, heap or temporary object, one past the end of an array, a non-const pointer field (`const_cast`), and a table
that is not const or is built at run time.

## Locales

`std::locale::classic()`, a `std::locale` built from another locale or from a `std::string` name, copying, comparing
and naming one (`name()`), and `imbue` on a stream the code owns are allowed. `std::locale::global` is refused: it
changes the default locale every thread reads. Facets are refused: `use_facet` returns a reference into a locale that
can go first, and a locale built from a facet pointer deletes the facet.

## Output iterators

An algorithm writes through its output iterator without a bounds check, so the output must be one that cannot run
past the end: `std::back_inserter(out)` or a stream iterator. The one plain iterator allowed is an in-place unary
transform, `std::transform(s.begin(), s.end(), s.begin(), f)` with the same `std::string`, `std::vector`,
`std::array` or `std::deque` variable: each result goes over the element it was computed from. The transform still
counts as assigning every element, so views into the elements end. The ranges form,
`std::ranges::transform(s, s.begin(), f)`, is refused (it passes `s` itself to the call along with an iterator into
it); write the iterator form. Any other output (`s.begin() + 1`, another container, a binary transform) is refused.

## Lambdas

- A lambda passed straight to a standard algorithm or `std::ranges` algorithm may capture by reference, but it may only
  read what it captures (scalars excepted).
- A lambda kept in a local variable may capture locals by reference and change them, as long as the variable is only
  called or handed to an algorithm. The checker treats each call as a write through every capture. It may not
  capture a view, a trusted class object or a container of them: a call could give it new borrows the checker does
  not see. Such a lambda may
  also capture `this` in a const method and const reference parameters, which it can only read.
- A lambda, function or function object the library calls (and your `<`, `==`, `=` and `swap` on types the library
  sorts, compares or moves) is checked as if the library might pass one object as two arguments:
  - writing through one parameter while using another is refused; take parameters by value or as views of const
    (`std::span<const T>`);
  - every way the object can be called is checked: its own or inherited `operator()`, and a conversion to a function
    pointer or reference, own or inherited. A parameter can write if a non-const reference, pointer or view is
    anywhere inside its type (`std::optional<std::span<T>>`, a struct holding a span). A type the checker cannot see
    into, or a callable wrapped in another library type (`std::reference_wrapper<std::function<...>>`), counts as
    one that can write;
  - where the library assigns the result back over an argument (`std::transform` in place, `std::accumulate`,
    `std::reduce`, `std::ranges::fold_left`, the scans), returning a reference or view into an argument is refused;
    return by value. Projections (`std::ranges::sort(v, {}, &P::name)`), `std::max` and `std::min` may return
    references;
  - a `mutable` lambda may not keep a view, iterator or container of views from one call to the next; keep an index.

## View classes

A class marked `[[gsl::Pointer]]` may hold references, views and iterators. A class with a reference or view field
(`string_view`, `span`, an iterator, another view class) is a view class without the mark, unless it has
`[[clang::lifetime_params]]`; a raw pointer field alone does not make one. The checker tracks it the way it tracks a
`string_view`: the view may not outlive what it refers to, and changing that object ends the view. A view class has no
destructor and no assignment operator of its own (so an output iterator that appends, `*it = c`, cannot be a view
class: use `std::back_inserter`). It may hold another view class as a field (one without lifetime parameters); the
outer view then borrows everything the inner one borrows, as one borrow.

The class's own methods may read the fields of another object of the class (`other.p_`); the value read borrows what
that object borrows, as a method's result would.

## Containers of views

`std::optional`, `std::vector`, `std::array` and `std::deque` may hold views: `std::string_view`, `std::span`, view
classes, and classes with lifetime parameters. A `std::span` may view such elements. The checker treats the container
as one value that borrows everything any element borrows:

- `push_back`, `insert`, `emplace`, `resize`, `assign`, `swap`, copying and assigning add the new elements' borrows.
  The container may not outlive any of them. `operator=`, `clear` and `reset` start over.
- An element taken out (`v[i]`, `front()`, `*o`, `value()`, range-for, an iterator, a span, a function given the
  container) carries the same borrows.
- An element is replaced only through the container's own variable (`v[i] = t`, `*o = t`). Writing a view through an
  iterator, a span or any other reference is refused, and so is handing the library an iterator or span that can write
  (`std::fill(v.begin(), v.end(), t)`, `std::copy` into `v.begin()`, an inserter). `std::ranges::fill(v, t)` and
  algorithms that only reorder (`std::ranges::sort`) are allowed.
- When the container gains borrows, references and iterators into it end, and so do references to the container itself.
- A class with several lifetime parameters is tracked as one: the container borrows all of them together.
- An optional must be checked before `*o` or `o->`. Structured bindings of a `std::array` of views are refused; index
  it instead.
- A view class may not hold a span or iterator over views as a field: a field carries one borrow, and those carry two.
- Assigning a view variable ends references to it (`const std::string_view &r = sv; sv = s;` ends `r`).
- Two views where one can write into what the other covers may not be in one container (`std::span<Node>` over `r`
  and over `r[0].children`, or the same `r` twice). Views of separate objects, and read-only views, may. This holds for
  every way the container gains an element. A container of views passed to a function is compared with the other
  arguments by what its elements borrow.
- `std::remove_if`, `std::unique` and `std::erase_if` over a container of mutable views are refused: their moves can
  leave two equal views.

## Your own containers

A container library of your own is trusted the way libc++ is when it is included as a system header (`-isystem`).
Mark each container `[[gsl::Owner]]`; nothing else changes in the library. Its own code (raw storage, destructor, copies,
`swap`) is not checked, as with `std::vector`. This works with no C++ standard library at all (`-nostdinc++`).
The code that uses it is:

- A method that returns a reference or view borrows the object (`int &r = v[0];`), shared if the method is const. A free
  function of the library that takes the container borrows from it.
- A non-const call invalidates borrows into the container, except a method with a const twin of the same name and parameters
  (`operator[]`, `front`, `begin`), which only hands out what is inside. `begin()` and `end()` count as such
  methods without a twin: a range-for loop already relies on them not moving the elements. Two references from `v[0]` and `v[1]` are fine.
- A raw pointer from any of its methods (or a `[[gsl::Pointer]]` class's) is refused (`*v.end()`, `v.find(x)`, `v.data()`): it may point one past the last
  element. A range-for loop over the container is allowed even when `begin()` returns `T*`, since the loop stops at
  `end()` and the container cannot change during it. Use range-for, an index, or a method that returns a reference.
- Fields, private bases and member pointers stay out of reach, and an explicit specialization of a member is refused.
  A private base's method that the container re-exports with `using Base::m;` is the container's own method.
- A free function of the library that takes a raw pointer (`sort(a.begin(), b.end())`) stays refused.
- Such a container is not given to a thread: the library may share an allocator between threads.

The library answers for its own code: a method with a const twin must not move the elements, and indexing must check
its bounds.

## Memory resources (std::pmr)

`std::pmr::vector`, `string`, `deque`, `list`, `map`, `set`, `unordered_map` and `unordered_set` are allowed, with the same
member rules as their `std::` versions. A container borrows the memory resource it was built with, and the borrow checker
keeps it from outliving that resource. The rules are the ones `safe-c-lean/SafeCxx/Pmr.lean` proves sound (`pmr_sound`): no
allocation, free or read through a container ever touches a released or destroyed arena, and no swap mixes two resources.

The resource argument must be one the checker can follow:

- none, `std::pmr::get_default_resource()` or `std::pmr::new_delete_resource()`: the default resource lives as long as the
  program, so the container doesn't borrow anything and may be returned or kept anywhere;
- `&a` for a local `std::pmr::monotonic_buffer_resource`, `unsynchronized_pool_resource` or `synchronized_pool_resource`
  (an arena's own upstream resource follows the same rule);
- a `std::pmr::memory_resource *` parameter marked `[[clang::lifetimebound]]`. Callers are held to the same rule, and the
  result may borrow what they pass.

```cpp
std::pmr::vector<int> squares(int n, std::pmr::memory_resource *r [[clang::lifetimebound]]) {
  std::pmr::vector<int> v(r);
  for (int i = 0; i < n; i++)
    v.push_back(i * i);
  return v;
}

int sum(int n) {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v = squares(n, &arena); // on the arena, gone with it
  int s = 0;
  for (int x : v)
    s += x;
  return s;
}
```

What each operation does to the resource:

| Operation | Resource of the result |
|---|---|
| copy (`auto c = v;`) | the default one: the copy may be returned |
| move (`auto w = std::move(v);`) | `v`'s: `w` borrows the arena too |
| assignment, `clear()`, `push_back`, `insert`, `emplace` | the target keeps its own; elements are rebuilt on it |
| `swap`, `splice`, `merge` | accepted only when the checker sees both built on the same local arena, or both on the default resource (SCX0212) |
| `iter_swap`, `swap_ranges` on std::pmr elements | refused (SCX0212) |
| `a.release()` | invalidates every borrow of `a`: a container still on it may not be used or destroyed after |
| the arena's end of scope | the same: a container on it must end first |

A field of a class is on the default resource unless it is marked `[[clang::lifetime]]`, so whatever builds it must be too
(SCX0214): a fresh container with no resource, a copy, a move of one on the default resource, or the result of a function
lent no arena. The same holds for a `std::pmr` container passed by value to a parameter not marked lifetimebound, which may
keep it in such a field. A std::pmr container may hold std::pmr containers but no other borrow (SCX0213): use the `std::`
container for `std::string_view` elements.

```cpp
struct Lines {
  std::pmr::vector<int> offsets; // on the default resource
};

Lines scan(int n) {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> scratch(&arena); // transient work on the arena
  for (int i = 0; i < n; i++)
    scratch.push_back(i);
  Lines l{std::pmr::vector<int>(scratch)}; // a copy is on the default resource
  return l;
}
```

Refused: a `memory_resource *` from anywhere else (a library function, a variable, an unannotated parameter, a field), a
`polymorphic_allocator` on its own, `get_allocator()`, `allocate` and `deallocate`, a class deriving from `memory_resource` or
an arena, `set_default_resource`, an arena at namespace scope, and an arena or a container on one shared with another thread
(the thread rules refuse it: an arena is not thread-safe, and `synchronized_pool_resource` is used as an unshared one). A
`std::vector`, `std::optional` or other wrapper of std::pmr containers is not followed as a local or field. Unchecked code
that calls `set_default_resource` is outside the guarantee, like any unchecked code: the default resource is trusted to live
as long as the program.

## Threads

To let threads work on the caller's locals, use `safe::join` (`<safe/join.hpp>`): each thread gets a reference to one
object, the threads are joined before the call returns, and two threads never get the same object:

```cpp
std::vector<int> left = ..., right = ...;
safe::join([](std::vector<int> &v) { std::sort(v.begin(), v.end()); }, left,
           [](std::vector<int> &v) { std::sort(v.begin(), v.end()); }, right);
```

Threads are `std::jthread`, which needs libc++ 20 or later (Xcode 16's libc++ has none). A thread receives only what it owns. To share data between threads, use one of these:

- `std::shared_ptr<const T>`.
- A `std::atomic<T>` whose `T` may itself move between threads (`atomic<int>`, not `atomic<int *>`).
- A **monitor class**:
  - It has a `std::mutex` field, and all its other fields are private.
  - Every method that touches a field starts with `std::scoped_lock` (or `lock_guard` or `unique_lock`) on that mutex.
  - It reaches fields only through `this`.
  - A condition variable wait (`std::condition_variable` or `std::condition_variable_any`) may appear only at the
    start of a locked method: as statements (`while (!ready_) cv_.wait(l);`), as `bool b = cv_.wait_for(...);`, or
    last as `return cv_.wait_for(...);` or `if (cv_.wait_for(...))`.

Which library classes threads may share is not written into the compiler: it comes from `safecxx-std.apinotes`, an
[API notes](https://clang.llvm.org/docs/APINotes.html) file installed next to the compiler's headers and loaded under
`-fsafe-cxx`. Its `ThreadAccess` key marks `std::function` and `std::any` as `one_thread` (never moving between threads),
`std::shared_ptr` and `std::weak_ptr` as `shared_owner` (movable only when what they share is shareable), and
`std::atomic` as `shareable`. Each entry is
trusted input, reviewed like an `__unsafe` member. Another library can state the same for its classes in its own API
notes; writing `[[clang::thread_access]]` in checked code is refused. A `shareable` entry claims that every non-const member is safe while other threads, or the caller, hold borrows of the object (no assignment or move that replaces or empties what a guard points into, no member that frees what another member handed out). That is what lets a coroutine take `T&` to such a class: the caller cannot see the writes the coroutine makes at a later resume, and the claim says none of them ends a borrow it holds. Only an API notes entry on the class itself counts, not one on a base, not an attribute in source, not a class inferred to be a monitor.

The same file can say what a library class is, with the `SafeCXXKind` key: `owner` (it owns what it holds, like
`std::vector`) or `view` (it borrows, like `std::string_view`), as if `[[gsl::Owner]]` or `[[gsl::Pointer]]` were
written in the library's header. Checked code may then hold the class and call its methods, and the borrow checker
tracks references into it as it does for std containers. An `owner` entry is a promise that the class checks its
bounds (as hardened libc++ does), so an entry is reviewed like an `__unsafe` member.
The std locks (`std::lock_guard`, `std::unique_lock`, `std::scoped_lock`, `std::shared_lock`) are views of their
mutex this way: a lock may not outlive the mutex it unlocks, in a `std::optional` or a container as on its own.
A view's constructor borrows the object any reference parameter names; for a library view of a plain object (a lock
of its mutex) the borrow is of the whole object, so `cv.wait(mu)` while a lock holds `mu` is fine.

```yaml
Namespaces:
  - Name: mylib
    Tags:
      - Name: Vec
        SafeCXXKind: owner
```

On an owner's methods, the `SafeCXXEffect` key says what a call does to the elements: `reads` (it hands out or reads
elements, like `at` or `begin`: a borrow of the object survives it), `keeps-elements` (it adds or relinks elements and
moves none, like `std::list::push_back`: a reference to an element survives it, an iterator does not) or `invalidates`.
A non-const method with no entry invalidates every borrow into the object, and the error names it: "no notes for
'mylib::Vec::resize', so the checker assumes it may move or free what 'v' holds". `safecxx-std.apinotes` states these
for the std containers and iterators, and is the only place the compiler learns them for std: a std member with no
entry gets the worst case. A library states them for its own classes in its own API notes, with the same keys and the
same meaning; only a note on a method in a system header counts. Writing `[[clang::safe_cxx_effect]]` in checked code
is refused. A library's own iterator class is not yet tracked like a std iterator, so `it = v.erase(it)` on one is
still refused: loop over indexes, or keep the elements in a std container. A raw pointer from an owner's method stays
refused whatever the notes say.

```yaml
      - Name: Vec
        SafeCXXKind: owner
        Methods:
          - Name: get
            SafeCXXEffect: reads
          - Name: grow
            SafeCXXEffect: invalidates
```

Two more keys, read only from `safecxx-std.apinotes`, cover the rest of the standard library. `SafeCXXMember` on a
std method with no `SafeCXXEffect` is `allowed` (checked code may call it; it changes the object unless it is const)
or `banned`. Checked code that calls a std member by name with neither is refused. `SafeCXXOwns` on a std class is
`true` when the class doesn't hold a reference into anything it was built from (its constructors copy or move in); it then
holds a borrow only through its type arguments, so `std::vector<std::string_view>` does. `false` says the class holds
one. A std class with neither note is taken to hold a borrow, unless it has no data at all (a comparator, a tag) or is
a view or an iterator. `SafeCXXKind: immutable_view` is a view of an object nobody changes once it is built:
`std::error_code` is one, of its category. It may not outlive a local category, but a function may return one tied to
no argument (a code from `std::generic_category()`); one returned by a function with no visible body borrows every
argument whose type may reach a category at any depth (`std::vector<Cat>`, `std::any`), but not a socket or a string;
and `std::expected<T, std::error_code>` is tracked as a container
of it, as `std::optional<std::string_view>` is.

A class that is neither a container nor a view (an event, an executor) is `TrustedInterface: true`: checked code may
call its methods, it doesn't promise anything about elements, and its own fields count as not holding borrows. A lock class in a
library that already carries Clang's Thread Safety Analysis `capability("...")` attribute counts as one without a
note. On a free function, `TrustedInterface: true` vouches for it where its parameters do not (one taking a
`std::vector` of the library's tasks). To keep a function or method from checked code while the library's own
templates still call it, mark it with Clang's `UnsafeBufferUsage: true` (`[[clang::unsafe_buffer_usage]]`); checked
code that calls it is refused. A library may write the same in its own header as
`[[clang::trusted_interface]]` on the class or function, or `[[clang::unsafe_buffer_usage]]` on the function;
`trusted_interface` in checked code is refused.

| API notes | Attribute in the header | Meaning |
|---|---|---|
| `SafeCXXKind: owner` | `[[gsl::Owner]]` | a container |
| `SafeCXXKind: view` | `[[gsl::Pointer]]` | a view |
| `TrustedInterface: true` on a class | `[[clang::trusted_interface]]`, or `capability("...")` on a lock | a plain library class |
| `TrustedInterface: true` on a function | `[[clang::trusted_interface]]` | vouched for checked code |
| `UnsafeBufferUsage: true` | `[[clang::unsafe_buffer_usage]]` | refused in checked code |


A library function or constructor whose declaration doesn't state lifetimes, given an argument that may hold a borrow (a
reference, a view, or a library class such as a task whose frame borrows), and returning a library class or one that
holds a view, is taken to keep every such argument: its result borrows them, and a method's result borrows the object
too; a std result that holds such a class (`std::unique_ptr<task>`, `std::optional<awaitable>`) counts as one. A temporary passed by rvalue reference is moved in, so the result takes only what it borrows; a named object passed by rvalue reference (`std::move(t)`) may be kept by reference, so the result borrows it too. `Lifetimebound` in
the notes, `[[clang::lifetimebound]]` or `[[clang::lifetimes]]` say exactly what it keeps instead. Because the borrow
checker cannot follow a construction inside `std::make_unique`, `std::make_shared` or `emplace`, a library class with
such a constructor may be built there only from no arguments.

```yaml
      - Name: thread_pool
        TrustedInterface: true
        ThreadAccess: shareable
      - Name: task
        SafeCXXKind: owner
        Methods:
          - Name: resume
            UnsafeBufferUsage: true
```

## Known over-strict refusals

These are safe programs the checker refuses today. Each has a rewrite that compiles. We keep them refused for now:
accepting more code is where holes have come from, so each one waits until it can be opened with a generated test
that covers every variant.

| Refused | Rewrite |
|---|---|
| A lambda that captures by non-const reference, passed to your own function template (`each(v, [&s](Node &n) { s += n.value; })`) | a range-for loop, a std algorithm (`std::ranges::for_each`), or return the result from the lambda |
| A reference to an element kept while you change something inside that element (`Node &first = v[0]; v[0].children.push_back(x);`) | keep the index (`first = 0`) and read `v[first]` |
| Writing a view through an iterator or a library algorithm into a container of views (`std::copy` into `v.begin()`, `*it = sv`) | assign by index on the container's own variable, `v[i] = sv`, or `push_back` |
| In-place `std::ranges::transform(v, v.begin(), f)` or `std::transform(v.begin(), v.end(), v.begin(), f)` | `for (auto &x : v) x = f(x);` |
| A mutable reference parameter in a function the standard library calls (`[](int &a, int &b)` as a comparator) | take parameters by value or by const reference |
| `std::vector` and `std::deque` constructors that take an allocator | use the default allocator |
| `std::exchange(c, d)` on containers of views: the returned container is treated as also borrowing what `d` borrows | use `std::swap` |

The generated conformance gate counts the rest: programs it refuses that are safe by its own rules. About
1,100 container-of-view insertions, 410 library calls compared with the same work in a loop, 180 objects passed twice,
and 15 others. Report one that blocks real code as an issue.

## Support headers: safe-cxx-std

For a few things real programs need, the standard library offers only a raw int or a raw pointer. The headers in
[safe-cxx-std](../safe-cxx-std) wrap them, so the code that uses them stays checked. They are plain C++17 (they build
with any clang++ or g++ at C++17, 20 or 23), and `safec++` passes their directory as `-isystem`, so their bodies are trusted like the
standard library's and need review like an `__unsafe` member. Checked code may call only what they vouch for: a method
of a `[[gsl::Owner]]` class, and a function marked `__unsafe` where it is declared (an `__unsafe` declaration in a
system header counts as vouched, as it does in a checked file). Results are `safe::result<T>`: under C++23 an alias of
`std::expected<T, std::error_code>`, before it a class with the same subset of its API, so the same code builds at
every standard. `-fsafe-cxx` accepts `-std=c++17` and later.

| Header | What | Why |
|---|---|---|
| `<safe/result.hpp>` | `safe::result<T>`: `explicit operator bool`, `has_value()`, `*r`, `r->`, `value()` (throws `std::system_error`), `error()` (a `std::error_code`), `value_or(v)`; made from a `T` or from `safe::fail(ec)` / `safe::fail(std::errc)`. `result<void>` for calls that return nothing | `std::expected` is C++23 only. `*r` and `r->` on a local that may hold an error are refused as for `std::expected`; before C++23 they also stop the program on an error (an unchecked temporary), as hardened libc++ does |
| `<safe/address.hpp>` (POSIX) | `safe::address`: a `sockaddr_storage` and its length, by value. `address::parse(ip, port)` for numeric IPv4 and IPv6 (anything else is `invalid_argument`), `to_string()` (`"127.0.0.1:80"`, `"[::1]:80"`), `family()`, `port()`, `==` | The socket calls take a `sockaddr *` and a length that must agree; the address keeps them together and only the headers pass them to the kernel |
| `<safe/fd.hpp>` (POSIX) | `safe::unique_fd`: owns a descriptor, move-only, closes it once in its destructor; `reset()`, `release()`, and `get()` for a C call no wrapper covers (a `const int &` that borrows the object). Made only by `safe::socket(domain, type)`, `safe::open(path, flags)` and `safe::accept(listener)`, which returns `result<std::pair<unique_fd, address>>`. On a `unique_fd`: `bind(fd, addr)`, `connect(fd, addr)`, `listen(fd, backlog)`, `peer_address(fd)`, `local_address(fd)`, `set_nonblocking(fd, on)`, `set_timeout(fd, recv, send)` (`std::chrono::milliseconds`), `set_reuse_address(fd, on)`, `socket_error(fd)` (`SO_ERROR`, for a nonblocking connect); `send` and `write` take a `std::string_view`, `std::string`, `std::vector<char>` or a string literal, `recv` and `read` a `std::string &` or `std::vector<char> &` (from C++20 also a `std::span`), all returning `result<std::size_t>` and retrying on `EINTR` (a nonblocking call with nothing to do is `resource_unavailable_try_again`). `safe::poll(entries, timeout)` takes a `std::vector` or `std::array` (or `std::span`) of `safe::pollfd_entry(fd, events)` and returns each entry's `revents`; `safe::ignore_sigpipe()` | `close(int)` is refused: a descriptor number outlives its close in every copy, and the next `open` reuses it. A `pollfd_entry` borrows its `unique_fd`, so moving or ending the descriptor while an entry is still polled is refused. A `unique_fd` may move to another thread |
| `<safe/net.hpp>` (POSIX) | `safe::resolve(host, port)` returns `result<std::vector<safe::address>>` | `getaddrinfo` hands back a linked list of raw pointers to free with `freeaddrinfo`; the header walks it |
| `<safe/parse.hpp>` | `safe::parse<T>(std::string_view)` for integers and floating point returns `result<T>`; `"12abc"`, `" 1"` and `""` are `invalid_argument`, too big is `result_out_of_range` (compare `error()` with a `std::errc`) | `std::stoi` throws and stops at the first bad character (`"12abc"` is 12); `std::from_chars` takes a pointer range checked code cannot form |
| `<safe/guarded.hpp>` | `safe::guarded<T>`: a mutex that owns its data (Rust's `Mutex<T>`). `lock()` returns a `safe::guard<T>`; `get()` or `*` on the guard gives the `T &` | A monitor class has to be written per type; this one holds any `T` |
| `<safe/synchronized.hpp>` | `safe::synchronized<T>`: a reader-writer lock that owns its data (Rust's `RwLock<T>`). `read()` returns a guard giving `const T &`, `write()` one giving `T &` | `std::shared_mutex` is refused: a method could write a field under the reader lock |
| `<safe/join.hpp>` | `safe::join(f1, a1, f2, a2, ...)`: runs each `f(a)` on its own thread and returns when all are done (Rust's `thread::scope`, rayon's `join`). Each `a` is a named, non-const object that no other argument overlaps, and each function captures only owned data. |

A TCP echo with no descriptor number, pointer or length in it:

```cpp
auto server = safe::socket(AF_INET, SOCK_STREAM).value();
safe::bind(server, safe::address::parse("127.0.0.1", 0).value()).value();
safe::listen(server).value();
auto [conn, peer] = safe::accept(server).value();
std::vector<char> buf(4096);
if (auto n = safe::recv(conn, buf); n && *n > 0) {
  buf.resize(*n);
  safe::send(conn, buf).value();
}
```

`poll` takes the entries by const reference and returns their `revents`: a container of entries that borrow their
descriptors may not be passed to be changed.


`guarded<T>` is checked with the lifetime machinery already described, and no callback is needed:

- A guard has a lifetime parameter bound to the guarded (`lock()` is lifetimebound), so it may not outlive it:
  destroying the guarded, or returning a guard of a local one, is refused.
- The guard is also an owner class: a reference from `get()` borrows the guard only, so it may not be used after the
  guard is gone and the lock released. A write through it ends the other references from that guard (as for a
  container), not the guard's own borrow.
- As for `std::unique_lock`, the guard's destructor counts as a use of its borrow (freeing the guarded while a guard
  lives is refused), and a field holding a guard is refused.
- A guard cannot be copied or moved, and it holds a pointer, so it never reaches another thread.
- `safecxx-std.apinotes` marks `guarded` sync, which holds only when `T` may move between threads: share it as
  `std::shared_ptr<safe::guarded<T>>` (`lock()` is const). `guarded<std::function<...>>` cannot be shared.
- A thread that locks a guarded it already holds stops (a `std::mutex` locked twice by one thread is undefined).

```cpp
auto total = std::make_shared<safe::guarded<long>>(0L);
std::jthread t([total] {
  auto l = total->lock();
  l.get() += 1;
});
```

`safe::synchronized<T>` has the same guard rules, with two guards: `read()` gives only `const T &`, `write()` gives `T &`.
It has no API notes entry: share it as `std::shared_ptr<const safe::synchronized<T>>`, which the checker accepts when a
const `T` hands out nothing writable (a `const std::unique_ptr<int>` still gives `int &`, so
`synchronized<std::unique_ptr<int>>` cannot be shared). A thread that locks one it already holds, in either mode, stops.

A class in a system header is a monitor only if API notes mark it as one: a `std::mutex` field there is not checked
against the monitor rules.

