// expect: an argument that overlaps a mutable reference argument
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
