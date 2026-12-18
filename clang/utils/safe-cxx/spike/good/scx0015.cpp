// example: SCX0015
class __unsafe Box {
  int *d;
public:
  __unsafe Box() : d(new int(7)) {}
  __unsafe ~Box() { delete d; }
  Box(const Box &) = delete;
  Box &operator=(const Box &) = delete;
  Box(Box &&) = delete;
  Box &operator=(Box &&) = delete;
};
int main() { Box a; return 0; }
