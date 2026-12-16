// safe::generator<T> (safe-cxx-std): a generator over a local vector, one
// taking a string by value, a read-only view, a const member coroutine used
// while its object lives, a captureless lambda and a template coroutine,
// iterated by range-for and by hand. Frame locals are borrowed across
// co_yield.
// run:
#include <safe/generator.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

safe::generator<int> evens(const std::vector<int> &v) {
  for (int x : v)
    if (x % 2 == 0)
      co_yield x;
}

safe::generator<std::string> words(std::string s) {
  std::string w;
  const std::string &cur = w;
  for (char c : s) {
    if (c == ' ') {
      co_yield cur;
      w.clear();
    } else {
      w += c;
    }
  }
  if (!w.empty())
    co_yield w;
}

safe::generator<char> firsts(std::span<const std::string> s) {
  for (const std::string &x : s)
    co_yield x.empty() ? '-' : x[0];
}

safe::generator<std::size_t> lengths(std::string_view sv) {
  std::size_t n = 0;
  for (char c : sv) {
    if (c == ',') {
      co_yield n;
      n = 0;
    } else {
      ++n;
    }
  }
  co_yield n;
}

template <class T> safe::generator<T> each(const std::vector<T> &v) {
  for (const T &x : v)
    co_yield x;
}

struct Counter {
  int n = 3;
  safe::generator<int> count() const {
    for (int i = 0; i < n; ++i)
      co_yield i;
  }
};

int main() {
  std::vector<int> v{1, 2, 3, 4};
  int sum = 0;
  for (int x : evens(v))
    sum += x;
  if (sum != 6)
    return 1;

  std::string joined;
  for (const std::string &w : words("ab cd ef"))
    joined += w;
  if (joined != "abcdef")
    return 2;

  std::vector<std::string> names{"x", "", "yz"};
  std::string fs;
  for (char c : firsts(names))
    fs += c;
  if (fs != "x-y")
    return 3;

  std::string csv = "a,bb,ccc";
  std::size_t total = 0;
  for (std::size_t n : lengths(csv))
    total = total * 10 + n;
  if (total != 123)
    return 4;

  Counter c;
  int cs = 0;
  for (int i : c.count())
    cs += i;
  if (cs != 3)
    return 5;

  auto squares = [](int n) -> safe::generator<int> {
    for (int i = 1; i <= n; ++i)
      co_yield i * i;
  };
  int sq = 0;
  for (int x : squares(3))
    sq += x;
  if (sq != 14)
    return 6;

  std::vector<std::string> ws{"p", "q"};
  auto g = each(ws);
  std::string out;
  for (auto it = g.begin(); it != g.end(); ++it)
    out += *it;
  if (out != "pq")
    return 7;
  return 0;
}
