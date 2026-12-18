// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// Round 7: a container gains borrows through an object expression that is not its variable (?:, comma, cast, std::forward); they go to every object it may denote.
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
int main(int argc, char**) { std::optional<Logger> a, b; { std::string s(40, 'a'); (argc ? a : b).emplace(s); } return 0; }
