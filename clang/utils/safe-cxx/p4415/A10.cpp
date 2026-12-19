// P4415R0 Appendix A, case A10: [[owner]] never released
// Original: https://godbolt.org/z/7js4cGcxE (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax) and the [[owner]] attribute (GCC profiles syntax). The code is otherwise as in the paper.

void f(){ int* p = new int{7}; (void)p; }
