// expect: 'saved' points into 'rows', which a later call may move or free before
// A callable that writes through its arguments, passed to a std algorithm that hands it
// two views of the same element (or one already borrowed). Rust refuses the borrows.
#include <algorithm>
#include <array>
#include <vector>

using Row = std::vector<int>;

bool grow(Row& row) {
    row.reserve(2'000'000);
    return true;
}

struct Base {
    operator decltype(&grow)() const { return grow; }
};

struct Predicate : Base {};

int main() {
    std::array<Row, 1> rows{Row(1'000'000)};
    const int& saved = rows[0][0];
    if (std::all_of(rows.begin(), rows.end(), Predicate{}))
        return saved;
    return 1;
}

