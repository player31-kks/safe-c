// expect: raw pointer passed to 'inet_ntop'; it reads or writes through the pointer with no bounds check [SCX0029]
// AF_INET6 reads 16 bytes from a 4-byte in_addr.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <string>
int main() {
  sockaddr_in a{};
  std::string ip(INET6_ADDRSTRLEN, '\0');
  return inet_ntop(AF_INET6, &a.sin_addr, ip.data(), ip.size()) != nullptr;
}
