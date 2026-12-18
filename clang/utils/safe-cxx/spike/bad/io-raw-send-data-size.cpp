// expect: raw pointer passed to 'send'; it reads or writes through the pointer with no bounds check [SCX0029]
// The data(), size() shape of one buffer was once accepted; safe::send takes
// the buffer itself.
#include <string>
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  std::string msg = "ping";
  return (int)send(fd, msg.data(), msg.size(), 0);
}
