// run:
// A shared number is read and assigned where it stands; one owner may still hand it out.
#include <algorithm>
#include <memory>
struct Stats {
  int hits = 0;
  bool on = false;
};
struct Copy {
  int n = 0;
  explicit Copy(const std::shared_ptr<int> &p) : n(*p) {}
};
static void inc(int &x) { x++; }
static int twice(const int &x) { return 2 * x; }
static int get(const std::shared_ptr<Stats> &s) { return s->hits; }
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  *p = 3;
  ++*q;
  (*p)++;
  *p += *q;
  if (*p > 2 && *q)
    *q = std::max(*p, 7);
  for (int i = 0; i < *q; ++i, ++*p)
    if (i == 1)
      break;
  auto add = [p] { *p += 1; };
  add();
  auto s = std::make_shared<Stats>();
  auto t = s;
  s->hits += 2;
  t->on = !s->on;
  t->hits++;
  const int &seen = s->hits;
  int n = s->on ? s->hits : *p;
  auto own = std::make_shared<int>(1);
  inc(*own);
  return twice(*p) == 24 && get(t) == 3 && seen == 3 && n == 3 && *own == 2 && Copy(q).n == 12 ? 0 : 1;
}
