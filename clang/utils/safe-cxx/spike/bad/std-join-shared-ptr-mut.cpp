// expect: 'p' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Both threads hold a shared_ptr<int> to one int and write it.
#include <safe/join.hpp>
#include <memory>
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  safe::join([](std::shared_ptr<int> &x) { ++*x; }, p, [](std::shared_ptr<int> &x) { ++*x; }, q);
}
