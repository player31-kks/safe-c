// expect: raw pointer passed to unchecked library function
// Not the size itself.
#include <ostream>
#include <string>
#include <string_view>
void put(std::ostream &o, std::string_view a) { o.write(a.data(), a.size() + 1); }
