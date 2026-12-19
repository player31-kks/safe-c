// P4415R0 Appendix A, case A12: unique_ptr::get(), then reset(), then use
// Original: https://godbolt.org/z/zbfM49Ec6 (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <memory>
void f(){ auto u=std::make_unique<int>(7); int* p=u.get(); u.reset(); *p=9; }
