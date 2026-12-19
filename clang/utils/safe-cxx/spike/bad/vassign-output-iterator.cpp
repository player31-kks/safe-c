// expect: an assignment operator in view class 'App'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
// Safe, but refused on purpose: the exemption that let a view class have
// operator= from a value holding no borrow (an appending output iterator) was
// removed (exemption audit). Use std::back_inserter.
// A view class may have operator= from a value that holds no borrow: an output iterator's *it = c.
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
int main() {
  std::string s;
  App a(s);
  a = 'h';
  *a++ = 'i';
  Sink k(s);
  k = '!';
  return s == "hi" && k.at0() == 'h' ? 0 : 1;
}
