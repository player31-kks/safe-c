// expect: const_cast is not allowed
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
void f(const std::string &s) { const_cast<std::string &>(s).clear(); }
