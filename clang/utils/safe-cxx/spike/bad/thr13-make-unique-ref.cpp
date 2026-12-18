// expect: '[&x] { ++x; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
int main() { int x = 0; auto t = std::make_unique<std::jthread>([&x] { ++x; }); ++x; }
