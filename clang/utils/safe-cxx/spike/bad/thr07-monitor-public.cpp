// expect: monitor field 'v_' is not private; other code would reach it without the lock [SCX0208]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
class M { public: int v_ = 0; void add(int n) { std::scoped_lock g(m_); v_ += n; } private: std::mutex m_; }; int main() { M m; m.add(1); }
