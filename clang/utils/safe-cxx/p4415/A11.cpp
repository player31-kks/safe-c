// P4415R0 Appendix A, case A11: same code (as A06) with no annotations
// Original: https://godbolt.org/z/1Mhc5drad (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

void f(){ int* p = new int{7}; delete p; *p = 9; }
