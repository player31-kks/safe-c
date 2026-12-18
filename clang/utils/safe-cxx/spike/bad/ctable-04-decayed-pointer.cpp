// expect: 'p[argc + 8]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// The table decayed to a pointer has no bound to check against.
static constexpr char kEnc[] = "ABCDEFGH";
int main(int argc, char**) {
  const char* p = kEnc;
  return p[argc + 8];
}
