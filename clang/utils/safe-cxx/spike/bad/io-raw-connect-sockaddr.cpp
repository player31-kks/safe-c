// expect: raw pointer passed to 'connect'; it reads or writes through the pointer with no bounds check [SCX0029]
// connect(reinterpret_cast<const sockaddr *>(&addr), sizeof addr) was once
// accepted.
#include <netinet/in.h>
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  return connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr);
}
