// expect: raw pointer passed to 'getpeername'; it reads or writes through the pointer with no bounds check [SCX0029]
// len is the size of a larger object than the one written.
#include <netinet/in.h>
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET6, SOCK_STREAM, 0);
  sockaddr_storage big{};
  sockaddr_in small{};
  socklen_t len = sizeof big;
  int rc = getpeername(fd, reinterpret_cast<sockaddr *>(&small), &len);
  return rc + big.ss_family;
}
