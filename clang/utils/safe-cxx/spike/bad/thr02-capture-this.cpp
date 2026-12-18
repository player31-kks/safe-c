// expect: '[this] { ++x; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
struct S { int x = 0; void go() { std::jthread t([this] { ++x; }); ++x; } }; int main() { S s; s.go(); }
