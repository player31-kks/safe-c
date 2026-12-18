// expect: 'Flusher' has a raw pointer field and its own destructor but no copy constructor, copy assignment, move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// The library runs an __unsafe element's destructor, copy or assignment, which may change what the element borrows (R1).
#include <cstdlib>
#include <string>
#include <vector>
class __unsafe Flusher {
  std::vector<int>* out_;
 public:
  __unsafe explicit Flusher(std::vector<int>& out) : out_(&out) {}
  __unsafe ~Flusher() { out_->resize(out_->size() + 100); }  // flush on destruction
};
int main() {
  std::vector<int> out{1};
  std::vector<Flusher> fs;
  fs.emplace_back(out);
  int& e = out[0];
  fs.clear();
  return e;
}
