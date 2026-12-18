// expect: 'Tag' has a raw pointer field and its own destructor but no copy assignment, move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// A temporary of an __unsafe class is destroyed after the code that frees what it borrows (R4 B).
#include <memory>
#include <string>
#include <cstddef>
class __unsafe Tag {
  std::string* s_ = nullptr;
public:
  __unsafe explicit Tag(std::string& s) : s_(&s) {}
  __unsafe Tag(const Tag& o) : s_(o.s_) {}
  __unsafe ~Tag() { volatile std::size_t n = s_->size(); (void)n; }
};
int main() { auto u = std::make_unique<std::string>(); const Tag& t = Tag(*u); u.reset(); (void)t; }
