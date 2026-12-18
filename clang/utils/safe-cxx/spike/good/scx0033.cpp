// example: SCX0033
#include <string>
#include <thread>
int main() {
  std::string s = "abc";
  std::jthread t([](std::string v) { (void)v.size(); }, s);
  return 0;
}
