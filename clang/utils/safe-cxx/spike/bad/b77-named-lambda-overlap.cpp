// expect: 'v[0]' overlaps another argument the call can write through; the write could change or free what 'v[0]' refers to [SCX0001]
#include <string>
#include <string_view>
#include <vector>
int main() { std::vector<int> v{1}; auto add = [&v](int& x) { v.push_back(1); ++x; }; add(v[0]); }
