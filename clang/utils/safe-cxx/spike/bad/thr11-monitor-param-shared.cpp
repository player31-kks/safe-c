// expect: monitor method parameter 'p' of type 'std::shared_ptr<int>' may still be reached by another thread; the method would share it across threads [SCX0210]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
class M { public: void set(std::shared_ptr<int> p) { std::scoped_lock g(m_); p_ = p; } private: std::mutex m_; std::shared_ptr<int> p_; }; int main() { M m; m.set(std::make_shared<int>(0)); }
