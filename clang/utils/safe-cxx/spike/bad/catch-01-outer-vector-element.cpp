// expect: does not live long enough
// A view of an element of a vector declared before the try, taken inside the
// try and read in the handler. The vector outlives the unwind, but a borrow
// taken inside a try block ends when its handler is entered, whatever it
// points into: take it before the try, or again in the handler.
#include <string>
#include <string_view>
#include <vector>
void boom();
int main() {
  std::vector<std::string> outer(1, std::string(40, 'v'));
  std::string_view sv;
  try {
    sv = outer[0];
    boom();
  } catch (...) {
    return sv[0];
  }
  return 0;
}
void boom() { throw 1; }
