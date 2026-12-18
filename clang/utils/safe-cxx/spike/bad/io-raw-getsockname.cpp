// expect: raw pointer passed to 'getsockname'; it reads or writes through the pointer with no bounds check [SCX0029]
// getsockname with a fresh socklen_t len = sizeof self was once accepted.
#include <netinet/in.h>
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in self{};
  socklen_t len = sizeof self;
  return getsockname(fd, reinterpret_cast<sockaddr *>(&self), &len);
}
