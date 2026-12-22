// run: a stream writes the bytes of a string_view, as it does a string's
#include <sstream>
#include <string>
#include <string_view>
static void put(std::ostream &o, std::string_view v) { o.write(v.data(), v.size()); }
int main() {
  std::ostringstream o;
  std::string s = "hello world";
  put(o, std::string_view(s).substr(0, 5));
  return o.str() == "hello" ? 0 : 1;
}
