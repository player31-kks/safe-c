// expect: must be given a variable by name
#include <string>
#include <string_view>
#include <vector>
static void add(std::vector<std::string_view> &out, std::string_view s [[clang::lifetime_capture_by(out)]]) { out.push_back(s); }
static std::string make() { return std::string("a string long enough to be on the heap"); }
static size_t count(const std::vector<std::string_view> &v) { size_t n = 0; for (std::string_view x : v) for (char c : x) n += c == 'a'; return n; }
int main(int argc, char **) {
  std::vector<std::string_view> v, w;
  { std::string s = make(); add(static_cast<std::vector<std::string_view> &>(v), s); }
  return (int)count(v) + (int)w.size() + (argc > 9);
}
