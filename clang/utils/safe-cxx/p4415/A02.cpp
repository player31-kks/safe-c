// P4415R0 Appendix A, case A02: &x escapes inside a returned vector<int*>
// Original: https://godbolt.org/z/84PcsK1ov (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <vector>
std::vector<int*> f(int* p){ int x=7; std::vector<int*> v{p,&x}; return v; }
