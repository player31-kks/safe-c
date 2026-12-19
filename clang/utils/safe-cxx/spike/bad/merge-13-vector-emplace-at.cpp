// expect: 'cell' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'cell' refers to [SCX0001]
// vector::emplace(pos, ...) forwards both views to Two's constructor.
#include <deque>
#include <cstdio>
#include <span>
#include <vector>

// Holds two views. A method could grow a row through `rows`
// and then read `cell`, which points into that row's old buffer.
struct Two {
  std::span<std::vector<int>> rows;
  std::span<int> cell;
  Two(std::span<std::vector<int>> r, std::span<int> c) : rows(r), cell(c) {}
};


int main() {
  std::vector<std::vector<int>> grid(1, std::vector<int>(1, 42));
  std::span<std::vector<int>> rows(grid);
  std::span<int> cell(grid[0]);
  std::vector<Two> v; v.emplace(v.end(), rows, cell);
}
