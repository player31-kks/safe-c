## What changed

- Containers of writable views are accepted again when their views don't overlap. Since v0.5.15, a `std::vector<std::span<Node>>` (or an array, span or deque of writable views into elements that own memory) was refused as a type. Now each view is checked as it enters the container, with the same overlap test used for function arguments, and only the step that creates an overlap is refused.
- Lean model: the rule is proved sound. Views checked non-overlapping as they are added are apart at run time, and the whole program stays free of dangling borrows.

## Upgrading

- Code refused since v0.5.15 for "a container of several views that can write elements owning memory" may now compile. Overlapping views now get "a view that overlaps one already in the container is not allowed in Safe C++" at the `push_back`, `insert` or braced list that adds them.
- Filling one view into several elements (`vector(n, view)`, `assign`, `resize` or `insert` with a count, `fill`) gets "filling a container of views that can write elements owning memory other than one view at a time". Add the views one at a time.
- Chunks of one vector made with `subspan` are still treated as overlapping. Keep chunks in separate containers, or store offsets.
