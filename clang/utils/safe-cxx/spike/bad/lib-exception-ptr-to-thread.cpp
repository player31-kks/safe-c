// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// An exception_ptr shares the thrown object with every copy, and what that
// object reaches is not checked: it stays on its thread (#177).
#include <exception>
#include <stdexcept>
#include <thread>

int main() {
  std::exception_ptr saved;
  try {
    throw std::runtime_error("boom");
  } catch (...) {
    saved = std::current_exception();
  }
  std::jthread t([saved] {
    try {
      std::rethrow_exception(saved);
    } catch (const std::exception &) {
    }
  });
  return 0;
}
