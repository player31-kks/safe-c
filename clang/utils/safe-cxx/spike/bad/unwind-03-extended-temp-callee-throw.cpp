// expect: temporary object does not live long enough
// Extended temporary in a try block, the throw comes from a callee.
#include <string>
#include <string_view>
void boom() { throw 1; }
int main() {
  std::string_view sv;
  try {
    const std::string &t = std::string(40, 't');
    sv = t;
    boom();
  } catch (...) {
    return sv[0];
  }
  return 0;
}
