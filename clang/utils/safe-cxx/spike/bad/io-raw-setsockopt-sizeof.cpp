// expect: raw pointer passed to 'setsockopt'; it reads or writes through the pointer with no bounds check [SCX0029]
// setsockopt(&one, sizeof one) was once accepted.
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  int one = 1;
  return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
}
