// expect: raw pointer passed to 'getpeername'; it reads or writes through the pointer with no bounds check [SCX0029]
// getpeername with a fresh socklen_t len = sizeof peer was once accepted.
#include <netinet/in.h>
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  return getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &len);
}
