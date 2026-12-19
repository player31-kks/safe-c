// expect: an assignment operator in view class 'App'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
class [[gsl::Pointer]] App {
  std::string &s_;

public:
  using iterator_category = std::output_iterator_tag;
  using value_type = char;
  using difference_type = std::ptrdiff_t;
  using pointer = void;
  using reference = void;
  App(std::string &s) : s_(s) {}
  App operator=(char c) {
    s_.push_back(c);
    return *this;
  }
  App operator*() { return *this; }
  App operator++() { return *this; }
  App operator++(int) { return *this; }
  std::size_t size() const { return s_.size(); }
};
class [[gsl::Pointer]] Sink {
  std::string_view s_;
  int n_ = 0;

public:
  Sink(std::string_view s) : s_(s) {}
  Sink operator=(char c) {
    n_ += c;
    return *this;
  }
  Sink operator*() { return *this; }
  char at0() const { return s_[0]; }
};
class [[gsl::Pointer]] V {
  std::string_view s_;

public:
  V(std::string_view s) : s_(s) {}
  V operator=(std::string_view v) {
    s_ = v;
    return *this;
  }
  char at0() const { return s_[0]; }
};
int main() {
  std::string keep = LONG;
  V v(keep);
  {
    std::string t = LONG;
    v = t;
  }
  return v.at0();
}
