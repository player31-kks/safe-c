// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// An init-capture by reference of a thread_local, run on another thread.
#include <thread>
thread_local int x = 0;
int main() {
  std::jthread t([&y = x] {
    for (int i = 0; i < 1000; ++i)
      y = y + 1;
  });
  for (int i = 0; i < 1000; ++i)
    x = x + 1;
  return 0;
}
