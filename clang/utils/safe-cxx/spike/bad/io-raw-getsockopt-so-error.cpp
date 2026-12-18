// expect: raw pointer passed to 'getsockopt'; it reads or writes through the pointer with no bounds check [SCX0029]
// getsockopt(SO_ERROR, &err, &errlen) with a fresh length was once accepted.
#include <sys/socket.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  int err = 0;
  socklen_t errlen = sizeof err;
  return getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &errlen);
}
