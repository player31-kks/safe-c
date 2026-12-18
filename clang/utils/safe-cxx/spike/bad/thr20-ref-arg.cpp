// expect: 'std::ref(v)' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
void f(std::vector<int>& v) { v.push_back(1); } int main() { std::vector<int> v; std::jthread t(f, std::ref(v)); v.push_back(2); }
