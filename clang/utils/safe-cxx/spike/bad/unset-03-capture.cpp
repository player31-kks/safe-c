// expect: [SCX0218]
// The lambda reads x before it is set.
int main() {
  int x;
  int sum = 0;
  auto read = [&] { sum += x; };
  read();
  x = 7;
  return sum;
}
