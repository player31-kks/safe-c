// expect: '[&x] { ++x; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
int main() { int x = 0; std::vector<std::jthread> ts; ts.emplace_back([&x] { ++x; }); ++x; }
