## What changed

- Holes closed where the standard library calls your code. When you pass a lambda, function or function object to an algorithm, the library calls it from its own code, which Safe C++ does not check. Such a callable now follows one contract:
  - its reference and view parameters may be the same object, so writing through one while another is in use is an error (comparators and predicates given one element twice);
  - where the library stores the result back over an argument (`transform` in place, `accumulate`, `reduce`, `fold_left`, the scans), the result may not borrow from the arguments: `std::transform(s.begin(), s.end(), s.begin(), [](const Node& n) -> const Node& { return n.kids[0]; })` is refused;
  - a `mutable` callable may not keep a view, iterator or container of views from one call to the next.
- `remove_if`, `unique` and `erase_if` over a container of writable views are refused, for both lambdas and named functions.
- Hole closed: a `std::vector` or `std::optional` of views passed at a call is compared with the other arguments by what its elements borrow.
- A comparator taking a writable view by const reference (`const std::span<Node>&`) or by `auto` is refused like one taking writable references.
- Globals of `std::atomic` numbers, bools and enums, and `std::atomic_flag`, are allowed. The mutable global error now suggests `std::atomic<T>`.
- One definition of a read-only view, shared by the type rules and the borrow checker.
- New gate: each library algorithm call is compared with a checked loop doing the same work (2608 pairs). Library calls accepted whose loop is refused went from 340 to 0.

## Still compiles

Projections returning references (`std::ranges::sort(people, {}, &P::name)`), `std::max` and `std::min` with a comparator, `std::for_each` that pushes into a different vector, accumulators taken by value, and comparators taking `const T&`.

## Upgrading

- A lambda given to `transform`, `accumulate` or `fold_left` that returns a reference into its argument: return by value.
- A `mutable` lambda that keeps a view or iterator between calls: keep an index instead.
- A comparator taking `const std::span<T>&` or `auto` over writable views: take `std::span<const T>`.
