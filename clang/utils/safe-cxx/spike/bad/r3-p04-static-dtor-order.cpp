// expect: static 'g' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
#include <string>
const std::string &name() {
  static const std::string s(100, 'x');
  return s;
}
struct G {
  int n = 0;
  ~G() { n = name()[50]; }
};
const G g;
int main() { return (int)name().size() - 100; }
