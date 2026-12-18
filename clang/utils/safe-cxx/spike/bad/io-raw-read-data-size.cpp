// expect: raw pointer passed to 'read'; it reads or writes through the pointer with no bounds check [SCX0029]
// The data(), size() shape of one buffer was once accepted; safe::read takes
// the buffer itself.
#include <string>
#include <sys/socket.h>
#include <unistd.h>
int main() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  std::string back(4, '\0');
  return (int)read(fd, back.data(), back.size());
}
