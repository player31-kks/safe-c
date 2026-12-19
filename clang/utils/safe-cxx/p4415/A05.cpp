// P4415R0 Appendix A, case A05: int* p = &x; return p; with no annotations
// Original: https://godbolt.org/z/ohMKbW9Go (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

int* f(){ int x=7; int* p=&x; return p; }
