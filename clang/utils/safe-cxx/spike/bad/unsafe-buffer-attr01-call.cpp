// expect: marked [[clang::unsafe_buffer_usage]], is not allowed
// A function its author marked [[clang::unsafe_buffer_usage]] (Safe Buffers):
// it trusts n instead of v.size().
#include <vector>

[[clang::unsafe_buffer_usage]] int sum_first(const std::vector<int> &v, int n);

int main() {
  std::vector<int> v{1, 2, 3};
  return sum_first(v, 10);
}
