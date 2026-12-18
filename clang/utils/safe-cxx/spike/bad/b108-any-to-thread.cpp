// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <any>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
int main() { std::any a = 1; std::jthread t([b = std::move(a)] { (void)b.has_value(); }); return 0; }
