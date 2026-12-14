## What changed

- Fixed a false refusal from v0.5.19: a call on a view class whose fields only read (a class holding a `std::string_view`) was treated as writing through what it borrows. Comparison operators such as `bool operator!=(const SP& o) const { return !(*this == o); }` and `friend bool operator==(BV a, BV b) { return a.compare(b) == 0; }` were refused although nothing writes. They compile again. A view class that can write (one holding `std::span<Node>`) is still compared as a writer.
- Ports checked against this release: ninja back to 7 of 11 files clean, cxxopts and fmt back to their earlier error counts.
- New gate in `check-all.sh` (`cxxconform`): every way libc++ offers to store a view into a vector, deque, array or optional is checked for overlapping writable views (2,322 programs), along with the earlier argument, value and library-callback families. 0 accepted programs that the rule refuses.
