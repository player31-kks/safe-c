// P4415R0 Appendix A, case A09: double delete
// Original: https://godbolt.org/z/4aa3c43eh (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax) and the [[owner]] attribute (GCC profiles syntax). The code is otherwise as in the paper.

void f(){ int* p = new int{7}; delete p; delete p; }
