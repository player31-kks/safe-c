// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// Stepping past the end of a source_location name stays refused.
#include <source_location>
#include <string_view>
int main() {
  auto loc = std::source_location::current();
  std::string_view sv(loc.file_name() + 1000);
  return (int)sv.size();
}
