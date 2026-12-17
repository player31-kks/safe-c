// expect: temporary object does not live long enough
// The same with an rvalue reference extending the temporary.
#include <string>
#include <string_view>
int main() {
  std::string_view sv;
  try {
    std::string &&t = std::string(40, 't');
    sv = t;
    throw 1;
  } catch (...) {
    return sv[0];
  }
  return 0;
}
