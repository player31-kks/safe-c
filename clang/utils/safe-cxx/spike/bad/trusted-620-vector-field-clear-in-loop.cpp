// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// Clearing a std::vector field of trusted objects while a range-for walks it
// ends the loop's iterator and element.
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
  int Bad() {
    int n = 0;
    for (const Child& c : children_) {
      if (c.Valid()) children_.clear();
      n++;
    }
    return n;
  }

 private:
  std::vector<Child> children_;
};
int main() {
  Merger m;
  return m.Bad();
}
