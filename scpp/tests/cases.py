"""Each consumer is compiled both as a single TU and as an importing module.
The same declaration and body are used for both layouts.
"""

API = """const int& view(const int& x [[clang::lifetimebound]]);
void copy_to(int& dst, const int& src);
const int& first(const int& a [[clang::lifetimebound]], const int& b);
const int& implicit_view(const int& x);
constexpr int mode() { if consteval { return 1; } else { return 2; } }
static_assert(mode() == 1);
"""
IMPL = """const int& view(const int& x [[clang::lifetimebound]]) { return x; }
void copy_to(int& dst, const int& src) { dst = src; }
const int& first(const int& a [[clang::lifetimebound]], const int& b) { return a; }
const int& implicit_view(const int& x) { return x; }
"""

SEQ = """const int& front_ref(const std::vector<int>& v [[clang::lifetimebound]]);
void grow(std::vector<int>& v);
std::span<const int> slice(const std::vector<int>& v [[clang::lifetimebound]]);
"""
SEQ_IMPL = """const int& front_ref(const std::vector<int>& v [[clang::lifetimebound]]) {
    return v.at(0);
}
void grow(std::vector<int>& v) { v.push_back(3); }
std::span<const int> slice(const std::vector<int>& v [[clang::lifetimebound]]) {
    return std::span<const int>(v);
}
"""


def run(body):
    return "int run() {\n    " + body.replace("; ", ";\n    ") + "\n}\n"


def vec(body):
    return run("std::vector<int> v{1, 2}; " + body)


# None means the program should compile, link and return 0 on Linux.
CORE = {
    "if_consteval": (None, run("return mode() - 2;")),
    "distinct": (None, run("int a=0, b=2; copy_to(a,b); return a-2;")),
    "live_ref": (None, run("int a=4; const int& r=view(a); return r-4;")),
    "irrelevant_temp": (None, run("int a=4; const int& r=first(a,9); return r-4;")),
    "overlap": ("SCX0001", run("int a=1; copy_to(a,a); return a;")),
    "temporary": ("SCX0215", run("const int& r=view(42); return r;")),
    "first_temp": ("SCX0215", run("int a=4; const int& r=first(9,a); return r;")),
    "implicit_temp": ("SCX0215", run("const int& r=implicit_view(42); return r;")),
    "local_escape": ("SCX0215", "const int& escape() { int a=1; return view(a); }\n"),
    # Current C++ behavior: Rust rejects this pattern, but the C++ int remains alive.
    "scalar_write": (None, run("int a=1; const int& r=view(a); a=2; return r-2;")),
}
STL = {
    "optional_value": (None, run("std::optional<int> o{42}; return o.value()-42;")),
    "optional_escape": (
        "SCX0215",
        "const int& escape() { std::optional<int> o{42}; return o.value(); }\n",
    ),
    "optional_replace": (
        "SCX0004",
        run("std::optional<int> o{42}; auto& r=o.value(); o.emplace(1); return r;"),
    ),
    "expected": (None, run("std::expected<int, int> x{42}; return x.value()-42;")),
    "span_live": (None, vec("auto s=slice(v); return s[0]-1;")),
    "copy_then_grow": (None, vec("int n=front_ref(v); grow(v); return n-1;")),
    "reborrow": (None, vec("grow(v); const auto& r=front_ref(v); return r-1;")),
    "ref_grow": ("SCX0004", vec("const auto& r=front_ref(v); grow(v); return r;")),
    "span_grow": ("SCX0004", vec("auto s=slice(v); grow(v); return s[0];")),
    "ref_clear": ("SCX0004", vec("const auto& r=front_ref(v); v.clear(); return r;")),
    "span_escape": (
        "SCX0215",
        "std::span<const int> escape() { std::vector<int> v{1,2}; return slice(v); }\n",
    ),
}
