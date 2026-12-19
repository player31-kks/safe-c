// P4415R0 Appendix A, case A15: vector::data(), then push_back
// Original: https://godbolt.org/z/9hnPhs3Wq (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <vector>
void f(){ std::vector<int> v{1,2}; int* p=v.data(); v.push_back(9); *p=7; }
