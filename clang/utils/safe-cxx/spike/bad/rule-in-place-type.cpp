// expect: std::in_place_type is not allowed
#include <any>
std::any make() { return std::any(std::in_place_type<int>, 3); }
