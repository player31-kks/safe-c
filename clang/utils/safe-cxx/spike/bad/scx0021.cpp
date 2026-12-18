// expect: parameter 'r' holds an __unsafe object whose destructor runs code; the caller destroys it after the callee's locals [SCX0021]
// example: SCX0021
class __unsafe Res {
  int *p_;
public:
  __unsafe Res() : p_(new int(1)) {}
  __unsafe ~Res() { delete p_; }
  Res(const Res &) = delete;
  Res &operator=(const Res &) = delete;
  Res(Res &&) = delete;
  Res &operator=(Res &&) = delete;
  __unsafe int get() const { return *p_; }
};
int use(Res r) { return r.get(); }
