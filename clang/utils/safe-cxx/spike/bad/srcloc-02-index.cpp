// expect: 'loc.file_name()[1000]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Indexing the raw pointer from file_name() stays refused.
#include <source_location>
int main() {
  auto loc = std::source_location::current();
  return loc.file_name()[1000];
}
