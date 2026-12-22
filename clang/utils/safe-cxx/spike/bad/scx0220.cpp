// expect: [SCX0220]
// example: SCX0220
#include <string>
#include <string_view>
struct [[gsl::Pointer]] Name {
  std::string_view text;
};
std::string full() { return "Ada Lovelace"; }
size_t length() {
  Name n(full());
  return n.text.size();
}
