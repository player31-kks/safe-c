// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
#include <string>
int main(int argc, char *argv[]) {
  std::string s(*(argv + 1));
  return argc + (int)s.size();
}
