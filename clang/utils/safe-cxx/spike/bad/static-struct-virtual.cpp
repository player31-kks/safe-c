// expect: static 'kS' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// Virtual dispatch: the checker cannot follow which destructor runs.
#include <string>
struct Shape {
  std::string name;
  virtual int sides() const { return 0; }
};
static const Shape kS{};
int main() { return kS.sides(); }
