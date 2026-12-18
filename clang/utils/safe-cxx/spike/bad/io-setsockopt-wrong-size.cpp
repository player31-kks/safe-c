// expect: raw pointer passed to 'setsockopt'; it reads or writes through the pointer with no bounds check [SCX0029]
// The option length is larger than the option object.
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  char one = 1;
  long big = 0;
  return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof big);
}
