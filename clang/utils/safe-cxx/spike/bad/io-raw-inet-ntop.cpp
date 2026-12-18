// expect: raw pointer passed to 'inet_ntop'; it reads or writes through the pointer with no bounds check [SCX0029]
// inet_ntop from &peer.sin_addr into ip.data(), ip.size() was once accepted.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <string>
int main() {
  sockaddr_in peer{};
  std::string ip(INET_ADDRSTRLEN, '\0');
  return inet_ntop(AF_INET, &peer.sin_addr, ip.data(), ip.size()) ? 0 : 1;
}
