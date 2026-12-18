// expect: raw pointer passed to 'poll'; it reads or writes through the pointer with no bounds check [SCX0029]
// One pollfd more than the vector holds.
#include <poll.h>
#include <vector>
int main() {
  std::vector<pollfd> fds(1);
  return poll(fds.data(), fds.size() + 1, 0);
}
