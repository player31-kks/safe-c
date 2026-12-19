// P4415R0 Appendix A, case A01: return &x of a local
// Original: https://godbolt.org/z/nnPr7aW17 (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

int* f(){ int x = 7; return &x; }
