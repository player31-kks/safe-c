// P4415R0 Appendix A, case A04: escapes inside a returned lambda capturing by reference
// Original: https://godbolt.org/z/hnjEEjoYs (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <functional>
std::function<int()> f(){ int x=7; return [&]{ return x; }; }
