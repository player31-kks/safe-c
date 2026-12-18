// expect: 'Cell' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A checked member of an __unsafe class may not name a raw field: only its
// __unsafe members answer for what the pointer points at.
class __unsafe Cell {
 public:
  Cell() { Alloc(); }
  Cell(const Cell&) = delete;
  Cell& operator=(const Cell&) = delete;
  ~Cell() { Free(); }
  void Reset() { Free(); }
  int Read() const { return *p_; }

 private:
  __unsafe void Alloc() { p_ = new int(3); }
  __unsafe void Free() { delete p_; }
  int* p_ = nullptr;
};
int main() {
  Cell c;
  c.Reset();
  return c.Read();
}
