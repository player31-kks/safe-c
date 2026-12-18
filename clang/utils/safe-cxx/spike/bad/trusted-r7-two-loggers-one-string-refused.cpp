// expect: 'v' holds several __unsafe objects whose destructors run code; one's destructor may free what another still borrows [SCX0027]
// Safe, but refused: a trusted class with a destructor is assumed to store a writable
// borrow unless marked [[gsl::Owner]], so a container of them is refused (rule T14).
// Round 7: an element built from s by a constructor taking const std::string & cannot change s, so a second emplace_back keeps the first element's borrow.
#include <string>
#include <vector>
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
int main() { std::string s(40, 'a'); std::vector<Logger> v; v.emplace_back(s); v.emplace_back(s); return 0; }
