// expect: does not live long enough
// A view of a heap string owned by a unique_ptr declared before the try,
// taken inside the try and read in the handler.
#include <memory>
#include <string>
#include <string_view>
void boom();
int main() {
  std::unique_ptr<std::string> p = std::make_unique<std::string>(40, 'h');
  std::string_view sv;
  try {
    sv = *p;
    boom();
  } catch (...) {
    return sv[0];
  }
  return 0;
}
void boom() { throw 1; }
