// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// A reference into a std::vector field of trusted objects ends when a checked
// member grows the vector: the push_back may move every element.
#include <vector>
class __unsafe Child {
 public:
  bool Valid() const { return valid_; }

 private:
  bool valid_ = true;
};
class __unsafe Merger {
 public:
  Merger() { children_.push_back(Child()); }
  bool Bad() {
    const Child& first = children_[0];
    for (int i = 0; i < 100; i++) children_.push_back(Child());
    return first.Valid();
  }

 private:
  std::vector<Child> children_;
};
int main() {
  Merger m;
  return m.Bad();
}
