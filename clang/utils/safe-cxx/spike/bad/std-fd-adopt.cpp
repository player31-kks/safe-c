// expect: 'adopt' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// Only the factories make a unique_fd: adopting a number another unique_fd
// owns would close it twice.
#include <sys/socket.h>
#include <safe/fd.hpp>
int main() {
  safe::unique_fd a = safe::socket(AF_INET, SOCK_STREAM, 0).value();
  safe::unique_fd b = safe::detail::fd_access::adopt(a.get());
  return b.valid();
}
