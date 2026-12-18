// expect: 'Node' is __unsafe but its base 'Counted<Node>' is not; a conversion to 'Counted<Node>' would drop what the object borrows, and the base's public members would reach state the class's unchecked code relies on [SCX0200]
// A CRTP base must be __unsafe too.
template <class D> struct Counted {
  int count = 0;
};
class __unsafe Node : public Counted<Node> {};
int main() {
  Node n;
  return n.count;
}
