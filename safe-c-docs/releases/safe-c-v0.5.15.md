## What changed

- Hole closed: a container of views was tracked as one borrow, so two of its views could overlap. Growing a vector through one view could then free memory the other view still read. This covered a `std::vector<std::span<Node>>`, an array of spans handed to a library algorithm, a fill constructor that copies one span, a returned container, and a container of a view class holding a reference, iterator or span. No variable, parameter, return type or temporary may now hold several views that can write elements owning memory.
- Lean model: values holding several borrows are now modeled, and the new rule is proved to close this hole.

## Upgrading

- A container of several writable views into elements that own memory now gets an error ("a container of several views that can write elements owning memory is not allowed in Safe C++"). Keep each view in a variable of its own, or store indices. Containers of const views (`std::span<const Node>`, `std::string_view`), views of elements that own nothing (`std::span<int>`), and `std::optional` of a view are still allowed.
