// expect: 'Base' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A checked class may not derive from an __unsafe class: it would reach the
// base's raw fields.
class __unsafe Base {
 public:
  Base() { Alloc(); }
  Base(const Base&) = delete;
  Base& operator=(const Base&) = delete;
  ~Base() { Free(); }
  void Reset() { Free(); }

 protected:
  int* p_ = nullptr;

 private:
  __unsafe void Alloc() { p_ = new int(5); }
  __unsafe void Free() { delete p_; }
};
class Derived : public Base {
 public:
  int Read() const { return *p_; }
};
int main() {
  Derived d;
  d.Reset();
  return d.Read();
}
