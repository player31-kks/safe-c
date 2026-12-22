// expect: [SCX0218]
int main(int argc, char **) {
  int x;
  auto set = [&] { x = 7; };
  if (argc > 5)
    set();
  return x;
}
