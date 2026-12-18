// expect: 'v_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
class M { public: static void poke(M& m) { m.v_ = 1; } private: std::mutex m_; int v_ = 0; }; int main() { M m; M::poke(m); }
