# Safe C++: trusted code

[Back to the Safe C++ guide](safe-cxx.md)

Put `__unsafe` before a function to stop checking its body. Its signature is still checked: callers see the same rules,
and a returned reference, pointer or view must name its source with `[[clang::lifetimebound]]` (a function with no
object and only scalar parameters that returns a pointer or reference to const needs none: it returns a static
or new memory, and must not change it on a later call). Use it for what the
rules cannot express, and keep these functions small. The two ports below needed 4 each.

`#pragma clang diagnostic` cannot lower a diagnostic in a Safe C++ file, except clang's stock dangling warnings
(`-Wdangling` and its parts, `-Wreturn-stack-address`): they misread views (an iterator of a temporary `std::span`
points into the viewed storage) and decide nothing. The borrow checker's own errors stay.

A view class's constructor cannot be `__unsafe`: its initializer list is what the view borrows, so it stays checked.
Move the unchecked work into an `__unsafe` helper called from the initializer list (`n_(length(s))`).

`__unsafe` must appear on the first declaration (a later declaration or definition may repeat it), since callers are
checked against that one; written only on a later one it is an error, for a template or a member of a class template
too. It covers the function it marks: a lambda
written inside an `__unsafe` function is part of that trusted body, but an explicit specialization of an `__unsafe`
template is a function of its own, checked unless it is marked `__unsafe` itself.

## Trusted classes

**Experimental.** Blind red-team rounds against trusted classes still find holes (round 17: 46 programs, all but
one now refused); each is fixed forward and added as a test. Code that uses no `class __unsafe` is not affected.

`class __unsafe Foo { ... };` marks a **trusted class**. It may hold what a checked class may not, and checked code
uses it as an opaque view of everything it was built from. The rules below are numbered so a review can cite them.

**What is a trusted class**

- T1. A class whose first declaration says `__unsafe`; a class nested in one; and a class made from an `__unsafe`
  class template. An explicit specialization of an `__unsafe` template is checked unless it is marked `__unsafe` itself.
  `__unsafe` written only on a later declaration is an error. Lambdas and `std` classes are never trusted.
- T2. Its fields may be raw pointers (owning or not), references, views, iterators, `mutable`, or union members.
  Only these declarations are let through: no code is unchecked because of them.

**Its own code**

- T3. A member is checked like any function unless it is marked `__unsafe` itself. Friends defined inside the class
  count as its code for T4 and T6.
- T4. A checked member may not name a **raw field**: a field holding a pointer, reference, view or iterator, a
  `mutable` field, a union member, or a static member that is not a constant of plain type. Reading, writing,
  passing, comparing it, and setting it in a checked constructor's initializer list are refused. Other fields
  (`std::string`, `std::vector<int>`, `int`, owners) are used freely, under the usual field rules (a scalar field
  needs a default). So is a `std::unique_ptr<T>` or `std::vector<T>` of a trusted class `T` (with the library's
  deleter or allocator), through `this` only, as a local of that type would be: what its objects are given must
  outlive the object, and must not point into it. A `std::vector` of trusted objects that may store a borrow and
  have a destructor (T14) stays raw; mark the element class `[[gsl::Owner]]` if it stores none.
- T5. Inside a checked member, a call on `*this` or passing `*this` follows T8 to T12 like any outside call: what a
  member gives the object must outlive it, so a local may not escape into `*this`.
- T6. What the author vouches for, and the only code to audit, is the `__unsafe` members and the copy, move,
  assignment and destructor of a class with raw fields (written or implicit; an implicit copy of a raw pointer is
  the class's choice). Each of them must keep three promises:
  (a) a result never borrows anything but the object, what the object borrows, and the arguments;
  (b) a const member doesn't change anything checked code can see: not the object, not what it borrows;
  (c) the memory behind the raw fields stays valid for as long as T8 to T13 say it is borrowed.
  A copy or move constructor also promises (d): the new object borrows what the source borrows, never the source
  object itself (it keeps no `&other`). Copies are everywhere, so the checker does not make them borrow the source.
  A by-value parameter is a local of the member: (a) counts it as an argument only for what T9 lets it lend. Storing
  a borrow of its own state in the object (`p_ = s.data()` for a `std::string s`, `&o` for any `o`) breaks (a).

**Bases**

- T7. Every base of a trusted class must be a trusted class: direct, virtual, CRTP and template bases; a dependent
  base is checked when the template is instantiated. A checked class may not derive from a trusted class. A `std`
  base is refused. (A checked base would drop what the object borrows on a conversion to it, and would let outside
  code reach the object's state through the base's public fields and members.) Hold such a type as a field instead.

**What checked code may do with an object of it**

- T8. Name no field of it, raw or not. Only the class's own code (T3) and nested and derived trusted classes can.
- T9. Every call to a member, from outside or from a checked member, is taken at its worst. The result, and any
  object the call builds or returns, may borrow the object, anything the object borrows, and anything any argument
  can lend, at any depth. A constructed object borrows everything its constructor was given that can hold a borrow.
  A braced list (`std::initializer_list`) lends its backing array, which ends with the full-expression, so
  `Foo f{1, 2, 3}` borrows a temporary. A `std::initializer_list` object is a view of that array: a copy of it, a
  by-value parameter, a variable, and one the library passes on (`emplace`, `std::in_place`, `make_optional`) all lend it.
  Built by the library from an object of the class (`emplace`, `emplace_back`,
  `std::make_unique`, `std::make_shared`, `std::in_place`), the new object may also borrow that object, as a direct
  construction may, unless it is a copy or move (T6 d).
  A number, enum or other scalar handed to such a build (`v.emplace_back(3)`, `std::make_unique<Own>(3)`) doesn't lend anything
  unless a constructor of the class could take it by reference.
  A by-value parameter is a copy that dies when the member returns. If its type can lend its own state through a
  call the member makes on it (a lambda or functor with by-value state, a `std::function`, an object with a method
  that gives a borrow to a non-const reference or pointer argument or returns one), the object and the result
  borrow that copy, so neither may be used after the call: `b.each([t](SRef& e) { e = SRef(t); })` then `b.first()`
  is refused, as it is for the standard algorithms. A standard owner taken by value (`std::string`,
  `std::vector`, `std::optional`, `std::unique_ptr`) does not count: what its accessors return is its own storage,
  which dies with the parameter, so keeping it breaks T6 (a) as `p_ = s.data()` does.
  A result of `std::for_each` (the callable it returns) or of a fold (`accumulate`, `reduce`, `transform_reduce`,
  `inner_product`, `ranges::fold_left` and the like) that holds an object of the class is refused: the callable or
  operation may have kept a borrow of an element there. Keep the state in a variable a lambda captures by reference.
- T10. A non-const call invalidates borrows into the object and into what it borrows. A const call doesn't invalidate any borrow.
  A destructor, copy, move or assignment the class writes (or a field's) is a non-const call on every object it
  touches, the source of a copy included, even a const one: `Foo b = a`, `push_back(a)` and `std::optional<Foo>(a)` end
  borrows into what `a` borrows. So does any library call that may destroy, copy, move or assign the objects held by
  a container, `std::optional` or smart pointer (`clear`, `erase`, `pop_back`, `reset`, `= std::nullopt`, `= nullptr`,
  assignment, a copy of the container, the reallocation in `push_back`): it invalidates borrows into what every element
  borrows. Const members, element accessors and `swap` of a `vector`, `deque`, `unique_ptr` or `shared_ptr` end
  nothing.
- T11. An object taken by non-const reference (a parameter of any function or constructor, or the object of a
  non-const member) may come back borrowing anything the call could lend. Through a base (`d.Reset(s)` for an
  inherited member, `d` passed for a `Base&`) the borrows go to the derived object `d`. Assignment, the class's own
  or that of a container or `std::optional` of such objects, adds what the source borrows without ending the old
  borrows; `o = std::nullopt` and `o.reset()` end them.
- T12. A call that can give the object borrows (T11, constructor calls included: `Setter x(r, s)`) must name the
  object where the checker can record them: its variable, a reference parameter, `*this` in the class's own code,
  or an element through its container's variable (`v[i]`, `v.front()`, `*o`, `o.value()`, `u->f()`). Through a
  local reference (`Foo& r = x; r = ...`, `for (Foo& e : v)`) it is refused.
- T13. Two arguments of one call, the object included, may overlap only if both are const references
  (`f(b, b)`, `b.g(b)`). The object counts as itself and as what it borrows: `h.extend(v)` is refused when `h`
  may hold a borrow of `v`, through `o->`, `u->` and a base or virtual member too.
- T14. Its destructor may use and change what it borrows (T10): the object, and any container or `std::unique_ptr`
  holding it, may not outlive those borrows. A virtual destructor counts as written even when it is `= default`:
  through `std::unique_ptr<Base>` it may be a derived class's destructor that runs.
  A local that holds one (directly or in such a container) may only borrow variables declared before it, even if
  the normal path ends the borrow first (`w.reset()`): an exception leaving the scope destroys the locals in reverse
  order and skips that cleanup. This is Rust's drop check.
  Two shapes the drop check cannot order are refused when the class can store a borrow (a field, a base's field or
  a field's field is a pointer, reference, view or iterator, however a borrow gets into it; a class marked
  `[[gsl::Owner]]` promises, as part of its audited contract, that its pointers are storage it owns): a by-value
  parameter holding one, which the caller destroys after
  the callee's locals (take it by reference), and a container of several that can store a mutable borrow, where
  destroying, `clear()` or `pop_*` runs one element's destructor while another still borrows what it frees (use
  one `std::optional` or `std::unique_ptr` per object).
- T15. No raw pointer to it in checked code (`p.get()`, a member returning one, `delete`). Hold it by value, by
  reference, in `std::unique_ptr` or `std::shared_ptr`, or in a container; `p->f()` on a smart pointer is allowed.
  The container is one of the containers of views (`vector`, `deque`, `array`, `optional`): a `std::map` of it, or a
  container of smart pointers to it, is refused, since the checker follows one level of elements and does not model a
  map's members.
- T16. A checked class may not hold one as a field. A checked template instantiated with it is checked under these
  rules at that instantiation.
- T17. It is never sent to or shared with a thread (not even as `std::shared_ptr<const T>`), and is never a monitor.
- T18. Braces that set its fields (aggregate initialization) and structured bindings of it are refused.

The audit list is the `__unsafe` members (T6), as with `__unsafe` functions, not whole classes. A checked member of
a trusted class is proven like any other function.

Promises that are easy to break by accident, for class authors:

- An owning raw pointer with a written destructor but no written copy gets an implicit copy that copies the pointer,
  and both objects free it. This is now enforced: a trusted class with a raw pointer field and a written destructor
  must declare its copy constructor, copy assignment, move constructor and move assignment (written, `= default` for
  a pointer that does not own, or `= delete`).
- A raw field that points into another field (`p_ = d_.data()`) is invalidated by any member that changes that
  field, checked members included: a checked `add()` that resizes `d_` leaves `p_` dangling for the next `__unsafe`
  read. The audit then covers every member that writes a field a raw field points into; prefer an index to a
  pointer.
