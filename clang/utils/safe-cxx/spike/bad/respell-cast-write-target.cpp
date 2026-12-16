// expect: local variable 'e' does not live long enough
#include <stdexcept>
#include <string>
int main() {
  const char *w = "";
  try {
    throw std::runtime_error(std::string(100, 'x'));
  } catch (const std::exception &e) {
    static_cast<decltype(w)&>(w) = e.what();
  }
  return *w;
}
