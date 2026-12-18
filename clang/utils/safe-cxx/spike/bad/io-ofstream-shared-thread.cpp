// expect: '[&out] { out << 1; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Two threads write one ofstream: its buffer is not locked.
#include <fstream>
#include <thread>
int main() {
  std::ofstream out("/tmp/safecxx-shared.txt");
  std::jthread t([&out] { out << 1; });
  out << 2;
  return 0;
}
