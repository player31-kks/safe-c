// expect: 'Wrap' is __unsafe but its base 'std::optional<std::string_view>' is not; a conversion to 'std::optional<std::string_view>' would drop what the object borrows, and the base's public members would reach state the class's unchecked code relies on [SCX0200]
// A dependent base of an __unsafe class template is checked when the
// template is instantiated.
#include <optional>
#include <string_view>
template <class B> class __unsafe Wrap : public B {};
int main() {
  Wrap<std::optional<std::string_view>> w;
  return w.has_value();
}
