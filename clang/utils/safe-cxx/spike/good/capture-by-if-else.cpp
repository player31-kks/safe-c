// run:
// The accepted form of picking a capture target at run time.
#include <string>
#include <string_view>
#include <vector>
static void add(std::vector<std::string_view> &out, std::string_view s [[clang::lifetime_capture_by(out)]]) { out.push_back(s); }
static std::string make() { return std::string("a string long enough to be on the heap"); }
static size_t count(const std::vector<std::string_view> &v) { size_t n = 0; for (std::string_view x : v) for (char c : x) n += c == 'a'; return n; }
int main(int argc, char **) {
  std::string s = make();
  std::vector<std::string_view> v, w;
  if (argc > 0)
    add(v, s);
  else
    add(w, s);
  return count(v) + w.size() == 0;
}
