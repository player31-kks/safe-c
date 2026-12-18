// expect: raw pointer passed to 'inet_ntop'; it reads or writes through the pointer with no bounds check [SCX0029]
// The length is another string's: inet_ntop writes past ip.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <string>
int main() {
  sockaddr_in6 a{};
  std::string ip(4, '\0');
  std::string other(INET6_ADDRSTRLEN, '\0');
  return inet_ntop(AF_INET6, &a.sin6_addr, ip.data(), other.size()) != nullptr;
}
