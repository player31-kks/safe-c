// P4415R0 Appendix A, case F1: int* f(){ return new int{9}; } (raw new returned from an unmarked function)
// Original: https://godbolt.org/z/Wb1WM8Edq (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

int* f(){ return new int{9}; }
