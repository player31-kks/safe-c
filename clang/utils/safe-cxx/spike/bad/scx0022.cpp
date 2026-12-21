// expect: this re-points the caller's view, reference or iterator at a borrow of something the signature does not name; callers would not keep it alive [SCX0013]
// example: SCX0022
#include <string>
#include <string_view>
void name(const std::string &s, std::string_view &out) { out = s; }
