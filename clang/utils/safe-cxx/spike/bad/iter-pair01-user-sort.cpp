// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
// A user sort(first, last) whose body may be unchecked, given ends from two vectors.
#include <vector>
void sort(std::vector<int>::iterator begin, std::vector<int>::iterator end);
void func(std::vector<int> vec1, std::vector<int> vec2) {
  sort(vec1.begin(), vec2.end());
}
