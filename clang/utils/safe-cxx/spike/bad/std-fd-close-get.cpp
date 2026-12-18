// expect: close() on a raw descriptor is not allowed; a raw descriptor could be closed twice, or used after its number goes to another file [SCX0063]
// Closing a unique_fd's descriptor behind its back: its destructor would
// close the number again.
#include <sys/socket.h>
#include <unistd.h>
#include <safe/fd.hpp>
int main() {
  safe::unique_fd fd = safe::socket(AF_INET, SOCK_STREAM, 0).value();
  return close(fd.get());
}
