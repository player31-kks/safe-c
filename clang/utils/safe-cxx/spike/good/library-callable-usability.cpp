// Callables the library calls that must keep compiling under the
// library-callable contract: projections returning a reference, std::max with
// a comparator, a by-reference capture writing a different container, folds
// with a by-value accumulator, and comparators on owning elements.
#include <algorithm>
#include <functional>
#include <numeric>
#include <ranges>
#include <string>
#include <vector>

struct P {
  std::string name;
  int age = 0;
};

int main() {
  std::vector<P> people(3);
  people[0].name = "b";
  people[1].name = "x";
  people[2].name = "a";
  std::ranges::sort(people, {}, &P::name);
  std::ranges::sort(people, {},
                    [](const P &p) -> const std::string & { return p.name; });
  int n = static_cast<int>(
      std::ranges::max_element(people, {}, [](const P &p) -> const int & {
        return p.age;
      }) != people.end());
  n += static_cast<int>(std::ranges::find(people, std::string("x"), &P::name) !=
                        people.end());

  int a = 1, b = 2;
  const int &m = std::max(a, b, [](int x, int y) { return x < y; });
  const int &l = std::min(a, b, [](int x, int y) { return x < y; });
  n += m + l;

  std::vector<P> out;
  std::for_each(people.begin(), people.end(),
                [&out](const P &x) { out.push_back(x); });

  std::vector<std::string> v = {"a", "b", "c"};
  std::string joined =
      std::accumulate(v.begin(), v.end(), std::string(),
                      [](std::string acc, const std::string &s) {
                        return acc + s;
                      });
  std::string folded = std::ranges::fold_left(
      v, std::string(),
      [](std::string acc, const std::string &s) { return acc + s; });

  std::sort(people.begin(), people.end(),
            [](const P &x, const P &y) { return x.age < y.age; });

  return n + static_cast<int>(joined.size() + folded.size() + out.size());
}
