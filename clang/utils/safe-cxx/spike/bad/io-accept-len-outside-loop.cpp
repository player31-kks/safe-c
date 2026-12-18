// expect: raw pointer passed to 'accept'; it reads or writes through the pointer with no bounds check [SCX0029]
// accept stores the peer's full address length in len; an IPv6 peer's (28) is
// more than a sockaddr_in holds, and the next accept writes that many bytes.
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
int main() {
  int lfd = socket(AF_INET6, SOCK_STREAM, 0);
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  for (int i = 0; i < 2; ++i)
    close(accept(lfd, reinterpret_cast<sockaddr *>(&peer), &len));
  return 0;
}
