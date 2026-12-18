// expect: the destructor of 'Conn' can throw; a container would be left holding a destroyed element [SCX0017]
// example: SCX0017
struct Conn {
  ~Conn() noexcept(false) {}
};
