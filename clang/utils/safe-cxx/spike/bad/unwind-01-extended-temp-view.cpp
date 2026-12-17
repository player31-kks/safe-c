// expect: temporary object does not live long enough
// A view of a lifetime-extended temporary in the try block, read in the handler.
#include <string>
#include <string_view>
int main() {
  std::string_view sv;
  try {
    const std::string &t = std::string(40, 't');
    sv = t;
    throw 1;
  } catch (...) {
    return sv[0];
  }
  return 0;
}
