// P4415R0 Appendix A, case A18: string::c_str(), then append, then read
// Original: https://godbolt.org/z/eYTfddsvf (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <string>
char f(){ std::string s="ab"; const char* p=s.c_str(); s.append("cdefghijklmnop"); return *p; }
