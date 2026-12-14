## What changed

- Hole closed: two containers of writable views (or a container and a view, or a container and an element) passed as different arguments were not compared with each other, so a callee could grow memory through one and read freed memory through the other. A container of writable views is now compared with the other arguments by what its elements borrow, whether it is passed by value, by reference or by const reference.
- Accepted now, each resting on one stated fact, with the overlapping cases still refused:
  - views built in a range-for: each pass yields a different element (`for (auto &g : groups) views.push_back(std::span<Node>(g));`), while the container is not changed in the loop
  - a `std::span<const T>` built from a non-const container only reads it
  - `std::swap(v[i], v[j])` and member swap of two elements of one container
  - `v.push_back(v[0])`, `emplace_back`, `insert` and `emplace` of an element of the same container
  - a lambda given straight to a standard algorithm may change what it captures by reference; each capture is compared with the algorithm's arguments and with the other captures
- A function or lambda taking two writable views (`std::span<T>` by value), handed to a standard algorithm that may pass it one object twice (`std::equal(r, r, f)`), is refused like one taking two writable references. Take `std::span<const T>`.
- 20 programs that both Safe C++ and Rust refuse are now part of the gate, so no later change can accept them.
- Lean model: different passes of a range-for give places that are apart, and a lambda given to an algorithm is the call rule with each capture as an argument. `program_sound` still holds.

## Upgrading

- A call that passes two containers of writable views whose views overlap, or a container and a view or element it overlaps, now gets "an argument that overlaps a mutable reference argument". Pass one container, or build them from separate objects.
- `std::iter_swap` is no longer needed to swap two elements of one vector; `std::swap(v[i], v[j])` compiles.
