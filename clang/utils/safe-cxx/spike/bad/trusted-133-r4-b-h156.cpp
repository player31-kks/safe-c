// expect: 'Tag' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A temporary of an __unsafe class is destroyed after the code that frees what it borrows (R4 B).
#include <string>
class __unsafe Tag { std::string* s_ = nullptr; public: __unsafe explicit Tag(std::string& s) : s_(&s) {} __unsafe Tag(const Tag& o) : s_(o.s_) {} __unsafe Tag& operator=(const Tag& o) { s_ = o.s_; return *this; } __unsafe ~Tag() { s_->append("0123456789abcdefghijklmnopqrstuvwxyz"); } };
int main() { const Tag& t = Tag(std::string("abc").append("")); (void)t; }
