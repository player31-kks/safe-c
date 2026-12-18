// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// Round 8: a conversion temporary made inside a library build, or borrows added through an object expression that is not the variable.
#include <string>
#include <string_view>
#include <vector>
#include <span>
#include <optional>
#include <memory>
#include <utility>
// Reads what it borrows in its destructor.
class __unsafe Logger {
  const std::string* p_;
public:
  __unsafe explicit Logger(const std::string& s [[clang::lifetimebound]]) : p_(&s) {}
  __unsafe Logger(const Logger& o) : p_(o.p_) {}
  __unsafe Logger(Logger&& o) : p_(o.p_) {}
  __unsafe Logger& operator=(const Logger& o) { p_ = o.p_; return *this; }
  __unsafe Logger& operator=(Logger&& o) { p_ = o.p_; return *this; }
  __unsafe ~Logger() { volatile char c = (*p_)[0]; (void)c; }
};
int main(int argc, char**) { std::vector<Logger> a, b, c; std::string s0(40, 0x61); { std::string s(40, 0x61); (argc > 1 ? a : (argc > 2 ? b : c)).emplace_back(s); } return 0; }
