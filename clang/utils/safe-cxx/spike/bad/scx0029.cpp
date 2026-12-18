// expect: raw pointer passed to 'read'; it reads or writes through the pointer with no bounds check [SCX0029]
// example: SCX0029
#include <unistd.h>
#include <vector>
long get(int fd) {
  std::vector<char> buf(16);
  return read(fd, buf.data(), buf.size() + 1);
}
