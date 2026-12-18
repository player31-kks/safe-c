// example: SCX0024
#include <atomic>
std::atomic<int> count{0};
int bump() { return ++count; }
