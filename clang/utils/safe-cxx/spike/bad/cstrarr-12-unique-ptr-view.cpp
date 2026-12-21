// expect: 'p' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
// A heap-held view outlives the array it views.
#include <memory>
#include <string_view>
int main() {
  std::unique_ptr<std::string_view> p;
  {
    const char buf[] = "hello";
    p = std::make_unique<std::string_view>(buf);
  }
  return (*p)[0];
}
