// example: SCX0213
#include <memory_resource>
#include <string_view>
#include <vector>
int count(std::string_view text) {
  std::pmr::vector<std::string_view> words;
  words.push_back(text);
  return (int)words.size();
}
// expect: a std::pmr container whose elements hold borrows (views, references) is not followed; the container already carries its resource's borrow [SCX0213]
