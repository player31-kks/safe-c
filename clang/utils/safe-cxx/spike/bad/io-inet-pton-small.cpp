// expect: raw pointer passed to 'inet_pton'; it reads or writes through the pointer with no bounds check [SCX0029]
// AF_INET6 writes 16 bytes into a 4-byte in_addr.
#include <arpa/inet.h>
#include <netinet/in.h>
int main() {
  sockaddr_in a{};
  return inet_pton(AF_INET6, "::1", &a.sin_addr);
}
