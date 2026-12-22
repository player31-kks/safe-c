// example: SCX0220
#include <string>
struct Name {
  std::string text;
};
std::string full() { return "Ada Lovelace"; }
size_t length() {
  Name n{full()};
  return n.text.size();
}
