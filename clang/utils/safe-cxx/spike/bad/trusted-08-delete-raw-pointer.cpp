// expect: 'Node' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// No raw pointer to an __unsafe class in checked code, and no delete.
#include <memory>
class __unsafe Node {
 public:
  Node() { Alloc(); }
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;
  ~Node() { Free(); }

 private:
  __unsafe void Alloc() { p_ = new int(1); }
  __unsafe void Free() { delete p_; }
  int* p_ = nullptr;
};
int main() {
  auto n = std::make_unique<Node>();
  Node* raw = n.get();
  delete raw;
  return 0;
}
