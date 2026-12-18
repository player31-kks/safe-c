// expect: raw pointer passed to 'accept'; it reads or writes through the pointer with no bounds check [SCX0029]
// The second accept gets the length the first one stored, which may be more
// than sizeof peer.
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
int main() {
  int lfd = socket(AF_INET6, SOCK_STREAM, 0);
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  close(accept(lfd, reinterpret_cast<sockaddr *>(&peer), &len));
  return accept(lfd, reinterpret_cast<sockaddr *>(&peer), &len);
}
