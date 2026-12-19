// P4415R0 Appendix A, case A03: escapes inside a returned struct with a reference member
// Original: https://godbolt.org/z/hYvrhhrPr (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

struct S { int& r; };
S f(){ int x=7; return S{x}; }
