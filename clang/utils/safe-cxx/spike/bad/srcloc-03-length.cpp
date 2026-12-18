// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// A length past the name's end reads beyond it.
#include <source_location>
#include <string_view>
int main() {
  auto loc = std::source_location::current();
  std::string_view sv(loc.function_name(), 100000);
  return sv[99999];
}
