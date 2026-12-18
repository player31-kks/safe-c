// expect: 'Part' is __unsafe but its base 'Common' is not; a conversion to 'Common' would drop what the object borrows, and the base's public members would reach state the class's unchecked code relies on [SCX0200]
// A virtual base must be __unsafe too.
struct Common {
  virtual ~Common() = default;
  int id = 0;
};
class __unsafe Part : public virtual Common {};
int main() {
  Part p;
  return p.id;
}
