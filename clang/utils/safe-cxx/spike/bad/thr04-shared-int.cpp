// expect: '[p] { ++*p; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
int main() { auto p = std::make_shared<int>(0); std::jthread t([p] { ++*p; }); ++*p; }
