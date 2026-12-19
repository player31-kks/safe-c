// P4415R0 Appendix A, case A17: map reference held across insert
// Original: https://godbolt.org/z/PPcacWd5s (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <map>
void f(){ std::map<int,int> m{{1,1}}; int& r=m[1]; m.insert({2,2}); r=7; }
