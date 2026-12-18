// expect: 'g_hits' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A global std::atomic is refused where it is defined, so its extern is too.
#include <atomic>
extern std::atomic<int> g_hits;
int main() { return g_hits.fetch_add(1); }
