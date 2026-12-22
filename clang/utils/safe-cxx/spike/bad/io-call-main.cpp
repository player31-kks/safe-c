// expect: calling main is not allowed
// Calling main again with a null argv breaks what argv[i] relies on.
#include <string>
int main(int argc, char **argv) {
  if (argc == 1)
    return main(5, nullptr);
  std::string s = argv[3];
  return (int)s.size();
}
