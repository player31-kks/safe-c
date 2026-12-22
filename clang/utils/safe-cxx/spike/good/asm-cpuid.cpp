// cpuid's four outputs reach the right variables, next to a live borrow.
#include <vector>
int main() {
  std::vector<unsigned> v{1, 2};
  const unsigned &first = v[0];
#if defined(__x86_64__)
  unsigned a = 0, b = 0, c = 0, d = 0;
  asm("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
  // Leaf 0: the vendor name is "GenuineIntel" or "AuthenticAMD" in b, d, c.
  bool intel = b == 0x756e6547 && d == 0x49656e69 && c == 0x6c65746e;
  bool amd = b == 0x68747541 && d == 0x69746e65 && c == 0x444d4163;
  if (a == 0 || (!intel && !amd))
    return 1;
#endif
  return first == 1 ? 0 : 2;
}
