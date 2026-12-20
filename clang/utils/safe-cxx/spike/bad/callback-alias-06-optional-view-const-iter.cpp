// expect: with the same element as both arguments
// A function pointer whose optional<span> parameter can write, given to std::equal over const iterators (core rule 6: writable anywhere inside the type).
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

using Row = std::vector<int>;
using View = std::span<Row>;

bool compare(std::span<const Row> a, std::optional<View> b) {
    const int& saved = a[0][0];
    (*b)[0].reserve(2'000'000);
    return saved == 0;
}

int main() {
    Row data[] = {Row(1'000'000)};
    std::array<View, 1> v{data};
    // The first parameter reads through the same span as the second.
    return std::equal(v.cbegin(), v.cend(), v.cbegin(), v.cend(), compare);
}

