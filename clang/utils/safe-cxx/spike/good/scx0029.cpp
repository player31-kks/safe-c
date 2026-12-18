// example: SCX0029
#include <safe/fd.hpp>
#include <vector>
bool get(const safe::unique_fd &fd) {
  std::vector<char> buf(16);
  return bool(safe::read(fd, buf));
}
