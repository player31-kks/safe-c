// P4415R0 Appendix A, case A16: string::data(), then append
// Original: https://godbolt.org/z/hYvdP9x8E (GCC p4324 branch, -std=c++23)
// Changed from the original: removed the file-level [[profiles::enforce(std::invalidation)]]; line (GCC profiles syntax). The code is otherwise as in the paper.

#include <string>
void f(){ std::string s="ab"; char* p=s.data(); s.append("cdefghijklmnop"); *p='z'; }
