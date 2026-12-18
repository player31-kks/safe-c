// expect: raw pointer passed to 'poll'; it reads or writes through the pointer with no bounds check [SCX0029]
// The count is another array's: poll reads past the one it is given.
#include <poll.h>
#include <array>
int main() {
  std::array<pollfd, 1> fds{};
  std::array<pollfd, 8> more{};
  return poll(fds.data(), more.size(), 0);
}
