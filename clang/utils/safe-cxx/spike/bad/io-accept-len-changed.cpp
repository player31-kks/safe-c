// expect: raw pointer passed to 'accept'; it reads or writes through the pointer with no bounds check [SCX0029]
// len is set larger than the address object before the call.
#include <netinet/in.h>
#include <sys/socket.h>
int main() {
  int lfd = socket(AF_INET6, SOCK_STREAM, 0);
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  len = 128;
  return accept(lfd, reinterpret_cast<sockaddr *>(&peer), &len);
}
