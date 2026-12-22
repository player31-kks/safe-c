// expect: raw pointer passed to unchecked library function
// The length is another view's.
#include <ostream>
#include <string>
#include <string_view>
void put(std::ostream &o, std::string_view a, std::string_view b) { o.write(a.data(), b.size()); }
