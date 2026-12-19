// P4415R0 Appendix A, case A08: delete inside a callee, use after it returns
// Original: https://godbolt.org/z/GscKT9W3K (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax) and the [[owner]] attribute (GCC profiles syntax). The code is otherwise as in the paper.

void kill(int* p);
void f(){ int* p = new int{7}; kill(p); *p = 9; }
