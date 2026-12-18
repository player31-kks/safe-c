// expect: '[g = std::move(f)] { g(); }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <any>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
int main() { std::function<int()> f = [] { return 1; }; std::jthread t([g = std::move(f)] { g(); }); return 0; }
