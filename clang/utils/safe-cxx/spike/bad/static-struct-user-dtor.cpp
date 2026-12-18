// expect: static 'kL' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// A destructor the user wrote can run at exit and read another static.
#include <string>
struct Logged {
  std::string name;
  ~Logged() {}
};
static const Logged kL{"x"};
int main() { return (int)kL.name.size() - 1; }
