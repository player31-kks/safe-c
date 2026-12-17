// expect: does not live long enough
// A view of a string declared before the try, taken in an inner try's handler
// that rethrows, read in the outer handler: the outer handler ends every
// borrow taken anywhere inside its try block, nested try statements included.
#include <string>
#include <string_view>
void boom();
int main() {
  std::string s(40, 's');
  std::string_view sv;
  try {
    try {
      boom();
    } catch (int) {
      sv = s;
      throw;
    }
  } catch (...) {
    return sv[0];
  }
  return 0;
}
void boom() { throw 1; }
