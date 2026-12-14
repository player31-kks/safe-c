## What changed

- Holes closed: a view class could set one borrow field from another (in the member initializer list, the constructor body, or a default member initializer), a lambda could capture a view by reference and hide its borrows from the checker, and the writable-view check gave up after 8 nested view classes and called the type safe. Each let two overlapping writable views free memory still in use.
- A view counts as read-only by what it is (`const T*`, `std::string_view`, `std::span<const T>`, an iterator whose `reference` is const, or a view class whose borrows all only read), not by its first template argument.
- Parameters now get the same "holds a borrow inside a class" rule as variables.
- Lean model: the borrow rules are proved to compose across calls. If every function passes the checker, no run of the whole program uses a dangling borrow.
- Includes the v0.5.15 fix (a container of several writable views into memory-owning elements is refused), whose macOS build did not finish.

## Upgrading

- A lambda that captures a reference, view or iterator by reference (`[&sv]`, `[&]` reading a local span) now gets an error. Capture it by copy: `[sv]`.
- A view class whose borrow field is set from another field, in the constructor body, or by a default member initializer that names a field now gets an error. Take each borrow as its own constructor parameter and set it in the member initializer list. `= nullptr` defaults are still fine.
- A parameter whose type is a class holding a borrow (`std::pair<std::span<T>, std::span<T>>`) now gets an error. Take the views as parameters of their own.
