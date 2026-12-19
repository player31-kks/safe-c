// P4415R0 Appendix A, case A07: conditional delete, then use
// Original: https://godbolt.org/z/4qP463zfT (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax) and the [[owner]] attribute (GCC profiles syntax). The code is otherwise as in the paper.

void f(int x){ int* p = new int{7}; if(0<x) delete p; *p = 10; }
