// Asm that only computes integers, next to a live borrow.
#include <vector>
static unsigned long long high(unsigned long long a, unsigned long long b) {
#if defined(__aarch64__)
  unsigned long long r;
  asm("umulh %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
  return r;
#else
  return static_cast<unsigned long long>((static_cast<unsigned __int128>(a) * b) >> 64);
#endif
}
int main() {
  std::vector<unsigned long long> v{1ull << 63, 4};
  const unsigned long long &first = v[0];
  unsigned long long n = v[1];
  asm volatile("" : "+r"(n) : : "memory");
  return high(first, n) == 2 && first == 1ull << 63 ? 0 : 1;
}
