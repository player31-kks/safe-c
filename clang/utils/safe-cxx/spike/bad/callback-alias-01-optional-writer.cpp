// expect: cannot use 'v' because the result of 'v.begin()' borrows it as non-const
// A callable that writes through its arguments, passed to a std algorithm that hands it
// two views of the same element (or one already borrowed). Rust refuses the borrows.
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
    return std::equal(v.begin(), v.end(), v.begin(), v.end(), compare);
}

