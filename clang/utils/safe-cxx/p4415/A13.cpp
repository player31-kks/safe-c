// P4415R0 Appendix A, case A13: iterator into a vector grown in a callee
// Original: https://godbolt.org/z/jqqrvrKnb (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <vector>
void g(std::vector<int>& v){ v.push_back(9); }
void f(){ std::vector<int> v{1,2}; auto p=v.begin(); g(v); *p=7; }
