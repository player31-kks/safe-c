// example: SCX0213
#include <string_view>
#include <vector>
int count(std::string_view text) {
  std::vector<std::string_view> words;
  words.push_back(text);
  return (int)words.size();
}
