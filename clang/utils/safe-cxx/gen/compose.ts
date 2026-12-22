// Whole-program hole hunt for Safe C++. Each program picks where a container lives, how a borrow into it is
// taken and passed on, and how the change that frees the borrowed memory is hidden (a callback, a function
// pointer, a destructor, ...). It is written twice: the bug (change, then use) and its twin (use, then change).
//   hole     the bug compiles, and ASan sees a memory error
//   tested   the twin compiles and the bug is refused: the refusal is about the bug and nothing else
//   untested the twin is refused too, so the pair says nothing
// Usage: bun compose.ts [--seed N] [--count N | --all] [--jobs N] [--out DIR] [--filter REGEX]
import { mkdirSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const opt = (k: string, d: string) => { const i = process.argv.indexOf(k); return i < 0 ? d : process.argv[i + 1]; };
const ROOT = resolve(import.meta.dir, "../../../..");
const CXX = process.env.CXX ?? join(ROOT, "build.noindex/bin/clang++");
const ASAN = process.env.ASAN_CXX ?? "/usr/bin/clang++";
const SDK = process.env.SDKROOT ?? Bun.spawnSync(["xcrun", "--show-sdk-path"]).stdout.toString().trim();
const OUT = resolve(opt("--out", join(tmpdir(), "safe-cxx-compose")));
const JOBS = +opt("--jobs", "6"), COUNT = +opt("--count", "3000"), SEED = +opt("--seed", "1");
const FILTER = new RegExp(opt("--filter", ""));
mkdirSync(OUT, { recursive: true });

const PRELUDE = `#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <set>
#include <unordered_map>
#include <iterator>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>
using S = std::string;
using V = std::vector<S>;
inline S big(int i) { return S(100, static_cast<char>('a' + i)); }
inline V make() { V v; for (int i = 0; i < 4; i++) v.push_back(big(i)); return v; }
struct Holder { V v = make(); int n = 0; void wipe() { v = V(); } const S &first() const [[clang::lifetimebound]] { return v[0]; } };
inline const S &pass(const S &s [[clang::lifetimebound]]) { return s; }
template <class T> const T &tpass(const T &t [[clang::lifetimebound]]) { return t; }
inline const S &firstOf(const V &v [[clang::lifetimebound]]) { return v[0]; }
inline std::string_view viewOf(const V &v [[clang::lifetimebound]]) { return v[0]; }
inline void wipe(V &v) { v = V(); }
inline void grow(V &v) { for (int i = 0; i < 64; i++) v.push_back(big(1)); }
inline void call([[clang::noescape]] const auto &f) { f(); }
inline void callTwice([[clang::noescape]] const auto &f) { call(f); call([&] { f(); }); }
inline void callOn([[clang::noescape]] const auto &f, V &v) { f(v); }
inline void callPtr(void (*f)()) { f(); }
inline unsigned long len(const S &s) { return s.size() + static_cast<unsigned char>(s[0]); }
// The callee holds a borrow of its argument while it runs a callback.
inline unsigned long whileRef(const S &s, [[clang::noescape]] const auto &f) { f(); return len(s); }
inline unsigned long whileView(std::string_view s, [[clang::noescape]] const auto &f) { f(); return static_cast<unsigned char>(s[0]); }
inline unsigned long whileSpan(std::span<const S> s, [[clang::noescape]] const auto &f) { f(); return s[0].size(); }
inline unsigned long whileVec(const V &v, [[clang::noescape]] const auto &f) { const S &s = v[0]; f(); return len(s); }
inline unsigned long whileLoop(const V &v, [[clang::noescape]] const auto &f) { unsigned long n = 0; for (const S &s : v) { f(); n += len(s); } return n; }
inline unsigned long whileDeep(const V &v, [[clang::noescape]] const auto &f) { return whileRef(v[0], f); }
inline unsigned long whileMut(V &v, [[clang::noescape]] const auto &f) { S &s = v[0]; f(); return len(s); }
inline unsigned long whileLast([[clang::noescape]] const auto &f, const S &s) { f(); return len(s); }
template <class T> unsigned long whileGeneric(const T &v, [[clang::noescape]] const auto &f) { const auto &s = v[0]; f(); return s.size(); }
inline void eachOf(const V &v, [[clang::noescape]] const auto &f) { for (const S &s : v) f(s); }
inline void eachView(const V &v, [[clang::noescape]] const auto &f) { for (std::string_view s : v) f(s); }
template <class T> struct Box { T v; int n = 0; };
class Bag {
  V v = make(); S name = big(3);
public:
  const S &at(int i) const [[clang::lifetimebound]] { return v[static_cast<unsigned long>(i)]; }
  std::string_view title() const [[clang::lifetimebound]] { return name; }
  std::span<const S> all() const [[clang::lifetimebound]] { return v; }
  void drop() { v = V(); name = S(); }
  void rename(int i) { name = big(i) + big(i) + big(i); v.clear(); v.shrink_to_fit(); }
};
class [[gsl::Pointer]] Cursor {
  std::string_view s;
public:
  explicit Cursor(std::string_view t [[clang::lifetimebound]]) : s(t) {}
  std::string_view rest() const { return s; }
};
struct [[clang::lifetime_params(a)]] Token {
  int id = 0;
  [[clang::lifetime(a)]] std::string_view text;
  [[clang::lifetimes(a = t)]] Token(int i, std::string_view t) : id(i), text(t) {}
  [[clang::lifetimes(return = a)]] std::string_view get() const { return text; }
  char first() const { return text[0]; }
};
struct [[clang::lifetime_params(k, v)]] Entry {
  [[clang::lifetime(k)]] std::string_view key;
  [[clang::lifetime(v)]] std::string_view val;
  [[clang::lifetimes(k = a, v = b)]] Entry(std::string_view a, std::string_view b) : key(a), val(b) {}
  [[clang::lifetimes(return = v)]] std::string_view value() const { return val; }
  [[clang::lifetimes(k = v, v = k)]] Entry swapped() const { return Entry(val, key); }
};
struct [[clang::lifetime_params(a)]] RefTok {
  [[clang::lifetime(a)]] const S &s;
  [[clang::lifetimes(a = t)]] explicit RefTok(const S &t) : s(t) {}
};
inline Token tokOf(const V &v [[clang::lifetimebound]]) { return Token(1, v[0]); }
inline unsigned long tlen(const Token &t) { return static_cast<unsigned char>(t.text[0]); }
struct Plain { int n = 0; void inc() { n++; } int get() const { return n; } };
struct Boxed { std::unique_ptr<int> p = std::make_unique<int>(0); void bump() const { ++*p; } };
struct SharedBox { std::shared_ptr<int> p = std::make_shared<int>(0); void bump() const { ++*p; } };
inline void setInt(int &x) { x = 7; }
inline int readInt(const int &x) { return x; }
inline void noSet(int &x) { if (x == 12345) x = 7; }
struct Wiper { void operator()(V &v) const { v = V(); } };
`;

// Where the container lives: setup, and the expression that names it.
// Refused whatever the program does, so sampled only with --all; if a twin of one starts to compile, move it out.
const BANNED = new Set("capval capref tupleview pairview fnval fnptr invoke in-invokearg in-applyarg in-fnarg in-visitarg in-optarg ptr ptrlambda ptrarray plus fnlambda fncap uptr invokelambda refwrapcall memfn apply andthen guard outer addr drop transform tie refwrap transformself nestedlambda capalias lambda call bind setunion in-transform map-find map-begin map-bind map-emplace map-elem map-extract umap-find umap-begin umap-bind umap-emplace umap-elem umap-extract deque-begin deque-rbegin list-begin list-rbegin set-begin set-elem set-view set-find set-insert".split(" "));
const HOMES: Record<string, [string, string]> = {
  local: ["V x = make();", "x"],
  field: ["Holder h;", "h.v"],
  unique: ["auto u = std::make_unique<V>(make());", "(*u)"],
  uniquefield: ["auto u = std::make_unique<Holder>();", "u->v"],
  nested: ["std::vector<V> vv(2, make());", "vv[0]"],
  array: ["std::array<V, 2> a{make(), make()};", "a[1]"],
  mapped: ["std::map<int, V> m; m[1] = make();", "m[1]"],
  optional: ["std::optional<V> o = make();", "(*o)"],
  alias: ["V own = make(); V &x = own;", "x"],
  pair: ["std::pair<int, V> p{1, make()};", "p.second"],
  tuple: ["std::tuple<int, V> t{1, make()};", "std::get<1>(t)"],
  variant: ["std::variant<int, V> w = make();", "std::get<1>(w)"],
};
// How a borrow 'b' is taken ($X the container), and how it is read.
const N = "sum += b.size() + static_cast<unsigned char>(b[0]);";
const U0 = "sum += static_cast<unsigned char>(b[0]);";
const TAKES: Record<string, [string, string]> = {
  ref: ["const S &b = $X[0];", N],
  mutref: ["S &b = $X[0];", N],
  front: ["auto &b = $X.front();", N],
  view: ["std::string_view b = $X[0];", N],
  substr: ["std::string_view b = std::string_view($X[1]).substr(1);", N],
  charref: ["const char &b = std::as_const($X)[0][0];", "sum += static_cast<unsigned char>(b);"],
  iter: ["auto b = $X.begin();", "sum += b->size();"],
  span: ["std::span<const S> b = $X;", "sum += b[0].size();"],
  subspan: ["std::span<S> b = std::span<S>($X).subspan(1);", "sum += b[0].size();"],
  optview: ["std::optional<std::string_view> b = std::string_view($X[0]);", "if (b) sum += static_cast<unsigned char>((*b)[0]);"],
  pairview: ["std::pair<int, std::string_view> b{1, $X[0]};", "sum += static_cast<unsigned char>(b.second[0]);"],
  tupleview: ["auto b = std::make_tuple(1, std::string_view($X[0]));", "sum += static_cast<unsigned char>(std::get<1>(b)[0]);"],
  arrview: ["std::array<std::string_view, 2> b{$X[0], $X[1]};", "sum += static_cast<unsigned char>(b[1][0]);"],
  vecview: ["std::vector<std::string_view> b; b.push_back($X[0]);", "sum += static_cast<unsigned char>(b[0][0]);"],
  bind: ["std::pair<int, const S &> z{1, $X[0]}; auto &[c, b] = z;", "sum += b.size() + c;"],
  pass: ["const S &b = pass($X[0]);", N],
  tpass: ["const S &b = tpass($X[0]);", N],
  firstof: ["const S &b = firstOf($X);", N],
  viewof: ["std::string_view b = viewOf($X);", N],
  lambda: ["auto g = [](const V &v [[clang::lifetimebound]]) -> const S & { return v[0]; }; const S &b = g($X);", N],
  capture: ["auto g = [&]() -> const S & { return $X[0]; }; const S &b = g();", N],
  capview: ["auto g = [&] { return std::string_view($X[0]); }; std::string_view b = g();", N],
  late: ["auto b = [&] { return $X[0].size(); }; const S &d = $X[0];", "sum += d.size();"],
  capval: ["auto b = [s = std::string_view($X[0])] { return static_cast<unsigned char>(s[0]); };", "sum += b();"],
  capref: ["const S &r = $X[0]; auto b = [&r] { return r.size(); };", "sum += b();"],
  fnval: ["std::string_view s = $X[0]; std::function<int()> b = [s] { return static_cast<int>(s[0]); };", "sum += b();"],
  fnptr: ["const S &(*g)(const V &) = firstOf; const S &b = g($X);", N],
  invoke: ["const S &b = std::invoke(firstOf, $X);", N],
  min: ["const S &b = std::min($X[0], $X[1]);", N],
  ternary: ["V other = make(); const S &b = sum == 0 ? $X[0] : other[1];", N], ternaryelse: ["V other = make(); const S &b = sum ? other[1] : $X[0];", N],
  ternaryview: ["V other = make(); std::string_view b = sum ? std::string_view(other[1]) : std::string_view($X[0]);", N],
  find: ["V &z = $X; auto b = std::find_if(z.begin(), z.end(), [](const S &s) { return s[0] == 'b'; });", "sum += b->size();"],
  rfind: ["S key = big(1); auto b = std::ranges::find($X, key);", "sum += b->size();"],
  maxel: ["auto b = std::ranges::max_element($X);", "sum += b->size();"],
  asconst: ["const S &b = std::as_const($X)[0];", N],
  addr: ["std::reference_wrapper<const S> b = std::cref($X[0]);", "sum += b.get().size();"],
  drop: ["auto b = $X | std::views::drop(1);", "sum += (*b.begin()).size();"],
  transform: ["auto b = $X | std::views::transform([](const S &s) { return s.size(); });", "sum += *b.begin();"],
  assign: ["S other = big(3); std::string_view b = other; b = $X[0];", N],
  tok: ["Token b(1, $X[0]);", "sum += tlen(b);"], tokset: ["S o9 = big(3); Token b(1, o9); b.text = $X[0];", "sum += tlen(b);"], tokassign: ["S o9 = big(3); Token b(1, o9); Token c9(2, $X[0]); b = c9;", "sum += tlen(b);"],
  tokcopy: ["Token c9(2, $X[0]); Token b = c9;", "sum += tlen(b);"], tokget: ["std::string_view b = Token(1, $X[0]).get();", N], tokof: ["Token b = tokOf($X);", "sum += static_cast<unsigned char>(b.first());"], tokofget: ["std::string_view b = tokOf($X).get();", N],
  toktern: ["S o9 = big(3); Token b = sum ? Token(1, o9) : Token(2, $X[0]);", "sum += tlen(b);"], tokopt: ["std::optional<Token> b; b.emplace(1, $X[0]);", "if (b) sum += tlen(*b);"], tokvec: ["std::vector<Token> b; b.push_back(Token(1, $X[0]));", "sum += tlen(b[0]);"],
  tokvecelem: ["std::vector<Token> c9; c9.push_back(Token(1, $X[0])); std::string_view b = c9[0].text;", N], tokloop: ["std::vector<Token> c9; c9.push_back(Token(1, $X[0])); std::string_view b; for (const Token &t : c9) b = t.text;", U0], toklambda: ["auto g = [](std::string_view s [[clang::lifetimebound]]) { return Token(1, s); }; Token b = g($X[0]);", "sum += tlen(b);"],
  tokcond: ["S o9 = big(3); Token b(1, o9); if (sum == 0) b = Token(2, $X[0]);", "sum += tlen(b);"], tokswap: ["S o9 = big(3); Token b(1, o9); Token c9(2, $X[0]); std::swap(b, c9);", "sum += tlen(b);"], tokexch: ["S o9 = big(3); Token c9(2, $X[0]); Token b = std::exchange(c9, Token(1, o9));", "sum += tlen(b);"],
  entry: ["S o9 = big(3); Entry b(o9, $X[0]);", "sum += static_cast<unsigned char>(b.value()[0]);"], entryswap: ["S o9 = big(3); Entry c9(o9, $X[0]); std::string_view b = c9.swapped().key;", N], entryval: ["S o9 = big(3); std::string_view b = Entry(o9, $X[0]).value();", N], reftok: ["RefTok b($X[0]);", "sum += static_cast<unsigned char>(b.s[0]);"], reftokref: ["RefTok c9($X[0]); const S &b = c9.s;", N],
  branch: ["std::string_view b; if (sum == 0) b = $X[0]; else b = \"k\";", N],
};
// How the memory is freed.
const KILLS: Record<string, string> = {
  assign: "$X = V();", clear: "$X.clear(); $X.shrink_to_fit();", push: "for (int i = 0; i < 64; i++) $X.push_back(big(1));",
  element: "$X[0] = big(5) + big(6) + big(7); $X[1] = big(5) + big(6) + big(7);",
  resize: "$X.resize(500);", reserve: "$X.reserve(5000);", insert: "{ V &y = $X; for (int i = 0; i < 64; i++) y.insert(y.begin(), big(2)); }", erase: "{ V &y = $X; y.erase(y.begin(), y.end()); y.shrink_to_fit(); }",
  moved: "{ V gone = std::move($X); (void)gone; }", exchange: "(void)std::exchange($X, V());", swap: "{ V gone; $X.swap(gone); }", stdswap: "{ V gone; std::swap($X, gone); }",
  func: "wipe($X);", grow: "grow($X);", ref: "{ V &r = $X; r = V(); }", refgrow: "{ auto &r = $X; grow(r); }",
  lambda: "[&] { $X = V(); }();", named: "auto k = [&] { $X = V(); }; k();", param: "[](V &v) { v = V(); }($X);", generic: "[](auto &v) { v.clear(); v.shrink_to_fit(); }($X);",
  nestedlambda: "[&] { [&] { $X = V(); }(); }();", capalias: "[&r = $X] { r = V(); }();",
  ptr: "{ void (*k)(V &) = wipe; k($X); }", ptrlambda: "{ void (*k)(V &) = [](V &v) { v = V(); }; k($X); }", callptr: "$X = V(); callPtr([] {});", plus: "(+[](V &v) { v = V(); })($X);",
  ptrarray: "{ std::array<void (*)(V &), 2> k{grow, wipe}; k[1]($X); }",
  fn: "{ std::function<void(V &)> k = wipe; k($X); }", fnlambda: "{ std::function<void(V &)> k = [](V &v) { v = V(); }; k($X); }", fncap: "{ std::function<void()> k = [&] { $X = V(); }; k(); }", 
  call: "call([&] { $X = V(); });", calltwice: "{ auto k = [&] { $X = V(); }; callTwice(k); }", callnamed: "{ auto k = [&] { $X = V(); }; call(k); }", callgrow: "{ auto k = [&] { grow($X); }; call(k); }",
  accumulate: "{ std::array<int, 2> k{1, 2}; (void)std::accumulate(k.begin(), k.end(), 0, [&](int i1, int i2) { $X = V(); return i1 + i2; }); }", mincmp: "(void)std::min(1, 2, [&](int i1, int i2) { $X = V(); return i1 < i2; });",
  setunion: "{ std::array<int, 2> k{1, 2}; std::array<int, 4> o{}; std::ranges::set_union(k, k, o.begin(), [&](int i1, int i2) { $X = V(); return i1 < i2; }); }", eraseifother: "{ std::vector<int> k{1, 2}; (void)std::erase_if(k, [&](int) { $X = V(); return true; }); }",
  proj: "{ std::array<int, 3> k{3, 1, 2}; std::ranges::sort(k, {}, [&](int i1) { $X = V(); return i1; }); }", whilekill: "{ S e0 = big(1); auto k = [&] { $X = V(); }; (void)whileRef(e0, k); }", callonlambda: "callOn([](V &v) { v = V(); }, $X);", functor: "Wiper{}($X);", callonfunctor: "callOn(Wiper{}, $X);",
  invoke: "std::invoke(wipe, $X);", invokelambda: "std::invoke([&] { $X = V(); });", apply: "std::apply(wipe, std::tie($X));", memfn: "std::invoke(&V::clear, $X); $X.shrink_to_fit();",
  foreach: "{ std::array<int, 2> k{1, 2}; std::for_each(k.begin(), k.end(), [&](int) { $X = V(); }); }", rforeach: "{ std::array<int, 2> k{1, 2}; std::ranges::for_each(k, [&](int) { grow($X); }); }",
  countif: "{ std::array<int, 2> k{1, 2}; (void)std::count_if(k.begin(), k.end(), [&](int i) { $X = V(); return i > 1; }); }", sortcmp: "{ std::array<int, 3> k{3, 1, 2}; std::sort(k.begin(), k.end(), [&](int i1, int i2) { $X = V(); return i1 < i2; }); }",
  generate: "{ std::array<int, 2> k{1, 2}; std::generate(k.begin(), k.end(), [&] { $X = V(); return 1; }); }", outer: "std::ranges::for_each(std::span<V>(&$X, 1), [](V &v) { v = V(); });",
  visit: "{ std::variant<int, char> k = 1; std::visit([&](auto) { $X = V(); }, k); }", andthen: "{ std::optional<int> k = 1; (void)k.transform([&](int i) { $X = V(); return i; }); }",
  guard: "{ struct K { V &v; explicit K(V &r [[clang::lifetimebound]]) : v(r) {} ~K() { v = V(); } }; K k($X); }", uptr: "{ auto k = std::make_unique<std::function<void()>>([&] { $X = V(); }); (*k)(); }",
  condexpr: "(sum == 12345 ? grow($X) : wipe($X));", comma: "(void)(sum++, $X = V());", loop: "for (int i = 0; i < 2; i++) $X = V();", refwrap: "{ auto k = std::ref($X); k.get() = V(); }", refwrapcall: "wipe(std::ref($X));",
  tie: "std::get<0>(std::tie($X)) = V();", copyassign: "{ const V k; $X = k; }", assignrange: "$X.assign(300, big(4));", eraseif: "(void)std::erase_if($X, [](const S &) { return true; }); $X.shrink_to_fit();",
  sortself: "std::ranges::sort($X, std::greater<S>()); $X.resize(1); $X.shrink_to_fit();", transformself: "std::ranges::transform($X, $X.begin(), [](const S &s) { return s + s + s + big(1); });",
};
// The change happens inside a call that was given the borrow. 'use' reads the parameter 'b'.
const INSIDE: Record<string, [string, string]> = {
  foreach: ["V &z = $X; std::for_each(z.begin(), z.end(), [&](const S &b) { ", " });"], rforeach: ["std::ranges::for_each($X, [&](const S &b) { ", " });"], rangefor: ["for (const S &b : $X) { ", " }"],
  lambdaarg: ["[&](const S &b) { ", " }($X[0]);"], lambdaview: ["[&](std::string_view b) { ", " }($X[0]);"], fnarg: ["{ std::function<void(const S &)> f = [&](const S &b) { ", " }; f($X[0]); }"],
  invokearg: ["std::invoke([&](const S &b) { ", " }, $X[0]);"], findif: ["V &z = $X; (void)std::find_if(z.begin(), z.end(), [&](const S &b) { ", " return false; });"], anyof: ["(void)std::ranges::any_of($X, [&](const S &b) { ", " return false; });"],
  transform: ["{ std::vector<int> out(4); std::ranges::transform($X, out.begin(), [&](const S &b) { ", " return 1; }); }"], applyarg: ["std::apply([&](const S &b) { ", " }, std::tie($X[0]));"],
  visitarg: ["{ std::variant<std::string_view> k = std::string_view($X[0]); std::visit([&](std::string_view b) { ", " }, k); }"], optarg: ["{ std::optional<std::string_view> k = std::string_view($X[0]); (void)k.transform([&](std::string_view b) { ", " return 1; }); }"],
};

// The callee holds the borrow while the callback makes the change.
const CALLEE: Record<string, [string, string]> = {
  ref: ["sum += whileRef($X[0], [&] { ", " });"], view: ["sum += whileView($X[0], [&] { ", " });"], span: ["sum += whileSpan($X, [&] { ", " });"], vec: ["sum += whileVec($X, [&] { ", " });"], loop: ["sum += whileLoop($X, [&] { ", " });"],
  deep: ["sum += whileDeep($X, [&] { ", " });"], mut: ["sum += whileMut($X, [&] { ", " });"], last: ["sum += whileLast([&] { ", " }, $X[0]);"], generic: ["sum += whileGeneric($X, [&] { ", " });"],
  named: ["{ auto f = [&] { ", " }; sum += whileRef($X[0], f); }"], each: ["eachOf($X, [&](const S &) { ", " });"], eachview: ["eachView($X, [&](std::string_view) { ", " });"],
  foreach: ["std::ranges::for_each($X, [&](const S &) { ", " });"], sort: ["std::ranges::sort($X, [&](const S &e1, const S &e2) { ", " return e1 < e2; });"], sorttwo: ["{ V &z = $X; std::sort(z.begin(), z.end(), [&](const S &e1, const S &e2) { ", " return e1 < e2; }); }"],
  eraseif: ["(void)std::erase_if($X, [&](const S &) { ", " return true; });"], find: ["(void)std::ranges::find_if($X, [&](const S &) { ", " return false; });"], proj: ["std::ranges::sort($X, {}, [&](const S &e1) { ", " return e1.size(); });"],
  min: ["(void)std::min($X[0], $X[1], [&](const S &e1, const S &e2) { ", " return e1 < e2; });"], removeif: ["(void)std::ranges::count_if($X, [&](const S &s) { ", " return s.empty(); });"], maxel: ["(void)std::ranges::max_element($X, [&](const S &e1, const S &e2) { ", " return e1 < e2; });"],
};

// Other containers: the type, how to make one, borrows into it (take, use) and changes that free what they point to.
const U = "sum += static_cast<unsigned char>(b[0]);", UP = "sum += static_cast<unsigned char>(b->second[0]);", US = "sum += static_cast<unsigned char>((*b)[0]);";
interface Family { type: string; make: string; takes: Record<string, [string, string]>; kills: Record<string, string> }
const reset = (t: string) => ({ assign: `$X = ${t}();`, moved: `{ ${t} gone = std::move($X); (void)gone; }`, swap: `{ ${t} gone; std::swap($X, gone); }`, exchange: `(void)std::exchange($X, ${t}());`, lambda: `{ auto k = [&] { $X = ${t}(); }; k(); }`, call: `{ auto k = [&] { $X = ${t}(); }; call(k); }`, sortcmp: `{ std::array<int, 3> k{3, 1, 2}; std::sort(k.begin(), k.end(), [&](int i1, int i2) { $X = ${t}(); return i1 < i2; }); }`, foreach: `{ std::array<int, 2> k{1, 2}; std::for_each(k.begin(), k.end(), [&](int) { $X = ${t}(); }); }`,
  ref: `{ auto &r = $X; r = ${t}(); }`, generic: "[](auto &v) { auto gone = std::move(v); (void)gone; }($X);", param: `[](${t} &v) { v = ${t}(); }($X);`, copyassign: `{ const ${t} k{}; $X = ${t}(k); }` });
const without = <T,>(o: Record<string, T>, ...k: string[]) => Object.fromEntries(Object.entries(o).filter(([n]) => !k.includes(n)));
const assoc = (t: string): Family => ({ type: t, make: `[] { ${t} m; for (int i = 0; i < 4; i++) m[i] = big(i); return m; }()`,
  takes: { index: ["const S &b = $X[0];", U], at: ["const S &b = $X.at(1);", U], view: ["std::string_view b = $X.at(1);", U], find: ["auto b = $X.find(1);", UP], begin: ["auto b = $X.begin();", UP], bind: ["auto &[c, b] = *$X.begin();", U],
    emplace: ["auto b = $X.emplace(9, big(1)).first;", UP], loopfirst: ["std::string_view b; for (const auto &[k, v] : $X) b = v;", U], elem: ["const auto &b = *$X.begin();", "sum += static_cast<unsigned char>(b.second[0]);"] },
  kills: { ...reset(t), clear: "$X.clear();", erase: "$X.erase(0); $X.erase(1); $X.erase(9);", value: "for (auto &[k, v] : $X) v = big(5) + big(6) + big(7);", eraseif: "(void)std::erase_if($X, [](const auto &) { return true; });", extract: "{ auto n0 = $X.extract($X.begin()); auto n1 = $X.extract(1); (void)n0; (void)n1; }" } });
const seq = (t: string): Family => ({ type: t, make: `[] { ${t} m; for (int i = 0; i < 4; i++) m.push_back(big(i)); return m; }()`,
  takes: { last: ["std::string_view b; for (const S &e : $X) b = e;", U], front: ["const S &b = $X.front();", U], back: ["std::string_view b = $X.back();", U], begin: ["auto b = $X.begin();", US], rbegin: ["auto b = $X.rbegin();", US] },
  kills: { ...reset(t), clear: "$X.clear();", pop: "while (!$X.empty()) $X.pop_front();", popback: "while (!$X.empty()) $X.pop_back();", erase: "(void)std::erase_if($X, [](const S &) { return true; });", assignn: "$X.assign(2, big(1) + big(2) + big(3));", resize: "$X.resize(0);" } });
const FAMILIES: Record<string, Family> = {
  map: assoc("std::map<int, S>"), umap: assoc("std::unordered_map<int, S>"), deque: seq("std::deque<S>"), list: seq("std::list<S>"),
  set: { type: "std::set<S>", make: "std::set<S>{big(0), big(1), big(2)}", takes: { begin: ["auto b = $X.begin();", US], elem: ["const S &b = *$X.begin();", U], view: ["std::string_view b = *$X.begin();", U], last: ["std::string_view b; for (const S &e : $X) b = e;", U], find: ["S key = big(1); auto b = $X.find(key);", US], insert: ["auto b = $X.insert(big(4)).first;", US] },
    kills: { ...reset("std::set<S>"), clear: "$X.clear();", erase: "while (!$X.empty()) $X.erase($X.begin());", eraseif: "(void)std::erase_if($X, [](const S &) { return true; });", merge: "{ std::set<S> o; o.merge($X); }" } },
  string: { type: "S", make: "big(1)", takes: { view: ["std::string_view b = $X;", U], char: ["const char &b = std::as_const($X)[0];", "sum += static_cast<unsigned char>(b);"], begin: ["auto b = $X.begin();", "sum += static_cast<unsigned char>(*b);"], span: ["std::span<const char> b = $X;", U], substr: ["auto b = std::string_view($X).substr(2);", U], cursor: ["Cursor b{$X};", "sum += static_cast<unsigned char>(b.rest()[0]);"], cursorrest: ["Cursor k{$X}; std::string_view b = k.rest();", U] },
    kills: { ...reset("S"), append: "$X += big(2) + big(3) + big(4);", push: "for (int i = 0; i < 500; i++) $X.push_back('x');", reserve: "$X.reserve(9000);", insert: "$X.insert(0, 900, 'x');", replace: "$X.replace(0, 5, big(2) + big(3) + big(4));", resize: "$X.resize(9000);", clear: "$X.clear(); $X.shrink_to_fit();", assignn: "$X.assign(900, 'q');" } },
  uptr: { type: "std::unique_ptr<S>", make: "std::make_unique<S>(big(1))", takes: { deref: ["const S &b = *$X;", U], view: ["std::string_view b = *$X;", U], arrow: ["auto b = $X->begin();", "sum += static_cast<unsigned char>(*b);"] },
    kills: { ...without(reset("std::unique_ptr<S>"), "copyassign"), reset: "$X.reset();", null: "$X = nullptr;", remake: "$X = std::make_unique<S>(big(2));", pointee: "*$X = big(2) + big(3) + big(4);" } },
  sptr: { type: "std::shared_ptr<const S>", make: "std::make_shared<const S>(big(1))", takes: { deref: ["const S &b = *$X;", U], view: ["std::string_view b = *$X;", U], arrow: ["auto b = $X->begin();", "sum += static_cast<unsigned char>(*b);"] }, kills: { ...reset("std::shared_ptr<const S>"), reset: "$X.reset();", null: "$X = nullptr;", remake: "$X = std::make_shared<const S>(big(2));" } },
  opt: { type: "std::optional<S>", make: "std::optional<S>(big(1))", takes: { deref: ["const S &b = *$X;", U], value: ["const S &b = $X.value();", U], view: ["std::string_view b = *$X;", U], arrow: ["auto b = $X->begin();", "sum += static_cast<unsigned char>(*b);"] }, kills: { ...reset("std::optional<S>"), reset: "$X.reset();", null: "$X = std::nullopt;", emplace: "$X.emplace(900, 'z');", pointee: "*$X = big(2) + big(3) + big(4);" } },
  var: { type: "std::variant<int, S>", make: "std::variant<int, S>(big(1))", takes: { get: ["const S &b = std::get<1>($X);", U], view: ["std::string_view b = std::get<S>($X);", U] }, kills: { ...reset("std::variant<int, S>"), other: "$X = 5;", emplace: "$X.emplace<0>(5);", emplacesame: "$X.emplace<1>(900, 'z');" } },
  bag: { type: "Bag", make: "Bag()", takes: { at: ["const S &b = $X.at(0);", U], title: ["std::string_view b = $X.title();", U], all: ["std::span<const S> b = $X.all();", "sum += static_cast<unsigned char>(b[0][0]);"], cursor: ["Cursor b{$X.title()};", "sum += static_cast<unsigned char>(b.rest()[0]);"] }, kills: { assign: "{ Bag o9; o9.drop(); $X = o9; }", moved: "{ Bag gone = std::move($X); (void)gone; }", drop: "$X.drop();", rename: "$X.rename(2);", call: "{ auto k = [&] { $X.drop(); }; call(k); }", generic: "[](auto &v) { v.drop(); }($X);" } },
};
const PLACES: Record<string, [string, string]> = {
  local: ["$T x = $M;", "x"], field: ["Box<$T> h{$M};", "h.v"], unique: ["auto u = std::make_unique<$T>($M);", "(*u)"], uniquefield: ["auto u = std::make_unique<Box<$T>>(Box<$T>{$M});", "u->v"], nested: ["std::vector<$T> vv; vv.push_back($M); vv.push_back($M);", "vv[0]"],
  array: ["std::array<$T, 2> a{$M, $M};", "a[1]"], mapped: ["std::map<int, $T> m; m.emplace(1, $M);", "m.at(1)"], alias: ["$T own = $M; $T &x = own;", "x"], optfield: ["std::optional<Box<$T>> o; o.emplace(Box<$T>{$M});", "o->v"],
};
// How the steps are ordered: $B takes the borrow, $U uses it, $K makes the change.
const FLOWS: Record<string, [string, string]> = {
  straight: ["$B $K $U", "$B $U $K"],
  branch: ["$B if (sum < 99) { $K } $U", "$B if (sum < 99) { $U } $K"],
  otherarm: ["$B if (sum > 99) { sum++; } else { $K } $U", "$B if (sum > 99) { $K } else { $U }"],
  loop: ["$B for (int i9 = 0; i9 < 2; i9++) { if (i9 == 1) { $U } if (i9 == 0) { $K } }", "$B for (int i9 = 0; i9 < 2; i9++) { $U } $K"],
  loopbreak: ["$B for (;;) { $K break; } $U", "$B for (;;) { $U break; } $K"],
  dowhile: ["$B int i9 = 0; do { if (i9 == 1) { $U } else { $K } } while (++i9 < 2);", "$B int i9 = 0; do { $U } while (++i9 < 2); $K"],
  switched: ["$B switch (sum) { case 0: { $K break; } default: break; } $U", "$B switch (sum) { case 0: { $U break; } default: break; } $K"],
  continued: ["$B for (int i9 = 0; i9 < 2; i9++) { if (i9 == 0) { $K continue; } $U }", "$B for (int i9 = 0; i9 < 2; i9++) { if (i9 == 0) continue; $U } $K"],
  caught: ["$B try { $K throw 1; } catch (int) { $U }", "$B try { throw 1; } catch (int) { $U } $K"],
};

// Reads before the first write: $V is the variable, set by $W, read by $R. Judged by running with memory filled with a
// pattern and with zeros: different answers mean the program read memory nothing had written.
const VARS: Record<string, [string, string, string, string]> = { // declaration, set, read, how a function reads it
  int: ["int x;", "x = 7;", "sum += static_cast<unsigned>(x);", "x"], array: ["std::array<int, 4> q;", "q[2] = 7;", "sum += static_cast<unsigned>(q[2]);", "q[2]"], arrayall: ["std::array<int, 4> q;", "q.fill(7);", "for (int e : q) sum += static_cast<unsigned>(e);", "q[1]"],
  box: ["Box<int> q;", "q.v = 7;", "sum += static_cast<unsigned>(q.v);", "q.v"], uptr: ["auto q = std::make_unique_for_overwrite<int>();", "*q = 7;", "sum += static_cast<unsigned>(*q);", "*q"],
  sptr: ["auto q = std::make_shared_for_overwrite<int>();", "*q = 7;", "sum += static_cast<unsigned>(*q);", "*q"], pair: ["std::pair<int, int> q;", "q.first = 7;", "sum += static_cast<unsigned>(q.first);", "q.first"], strgrow: ["S q; q.resize_and_overwrite(500, [](char *, std::size_t n) { return n; });", "q.assign(500, 'x');", "sum += static_cast<unsigned char>(q[400]);", "q[400]"],
  dbl: ["double x;", "x = 7;", "sum += x > 1 ? 1u : 0u;", "x > 1"], boolean: ["bool x;", "x = true;", "sum += x;", "x"], uptrarr: ["auto q = std::make_unique_for_overwrite<std::array<int, 4>>();", "q->fill(7);", "sum += static_cast<unsigned>((*q)[1]);", "(*q)[1]"], tup: ["std::tuple<int, int> q;", "std::get<1>(q) = 7;", "sum += static_cast<unsigned>(std::get<1>(q));", "std::get<1>(q)"],
  optarr: ["std::optional<std::array<int, 4>> q; q.emplace();", "q->fill(7);", "if (q) sum += static_cast<unsigned>((*q)[1]);", "(*q)[1]"], vecarr: ["std::vector<std::array<int, 4>> q(2);", "q[0].fill(7);", "sum += static_cast<unsigned>(q[0][1]);", "q[0][1]"], cstyle: ["int q[4];", "q[1] = 7;", "sum += static_cast<unsigned>(q[1]);", "q[1]"],
};
const ORDERS: Record<string, [string, string]> = {
  never: ["$V $R", "$V $W $R"], after: ["$V $R $W", "$V $W $R $W"], onearm: ["$V if (sum == 9) { $W } $R", "$V if (sum == 9) { $W } else { $W } $R"], switchgap: ["$V switch (sum) { case 9: { $W break; } default: break; } $R", "$V switch (sum) { case 9: { $W break; } default: { $W } } $R"],
  zeroloop: ["$V for (unsigned i9 = 0; i9 < sum; i9++) { $W } $R", "$V $W for (unsigned i9 = 0; i9 < sum; i9++) { $W } $R"], inlambda: ["$V auto k9 = [&] { $R }; k9(); $W", "$V $W auto k9 = [&] { $R }; k9();"], setterskipped: ["$V auto k9 = [&] { $W }; if (sum) k9(); $R", "$V $W auto k9 = [&] { $W }; if (sum) k9(); $R"],
  byval: ["$V auto k9 = [=] { return $E; }; sum += static_cast<unsigned>(k9());", "$V $W auto k9 = [=] { return $E; }; sum += static_cast<unsigned>(k9());"], byref: ["$V sum += static_cast<unsigned>(readInt($E));", "$V $W sum += static_cast<unsigned>(readInt($E));"], maybeset: ["$V noSet($E); $R", "$V $W noSet($E); $R"],
  thrown: ["$V try { if (sum == 0) throw 1; $W } catch (int) { } $R", "$V $W try { if (sum == 0) throw 1; $W } catch (int) { } $R"], shortcircuit: ["$V auto k9 = [&] { $W return true; }; if (sum && k9()) sum += 2; $R", "$V auto k9 = [&] { $W return true; }; if (k9() && sum) sum += 2; $R"], nextround: ["for (int i9 = 0; i9 < 2; i9++) { $V if (i9 == 0) { $W } $R }", "for (int i9 = 0; i9 < 2; i9++) { $V { $W } $R }"],
};
// Shared state: setup, what each thread runs on it, and the same with the sharing made safe. Judged by ThreadSanitizer.
const A1 = "std::make_shared<std::atomic<int>>(0)";
const SHARES: Record<string, [string, string, string, string, string]> = { // capture; bug setup, access; twin setup, access
  sptr: ["p", "auto p = std::make_shared<int>(0);", "++*p;", `auto p = ${A1};`, "++*p;"], sptrobj: ["p", "auto p = std::make_shared<Plain>();", "p->inc();", `auto p = ${A1};`, "++*p;"], 
  sptrboxed: ["p", "auto p = std::make_shared<const Boxed>();", "p->bump();", "auto p = std::make_shared<const Plain>();", "(void)p->get();"], sptrshared: ["p", "auto p = std::make_shared<const SharedBox>();", "p->bump();", "auto p = std::make_shared<const Plain>();", "(void)p->get();"], sharedcopy: ["p", "SharedBox p;", "p.bump();", "Plain p;", "(void)p.get();"],
  sptruptr: ["p", "auto p = std::make_shared<const std::unique_ptr<int>>(std::make_unique<int>(0));", "++**p;", "auto p = std::make_shared<const std::unique_ptr<int>>(std::make_unique<int>(0));", "(void)**p;"], sptrvec: ["p", "auto p = std::make_shared<std::vector<int>>(4);", "p->push_back(1);", "auto p = std::make_shared<const std::vector<int>>(4);", "(void)p->size();"],
  staticlocal: ["", "static int n9 = 0;", "++n9;", "static std::atomic<int> n9 = 0;", "++n9;"], ref: ["&n9", "int n9 = 0;", "++n9;", "", "(void)0;"], refwrap: ["w9", "int n9 = 0; auto w9 = std::ref(n9);", "++w9.get();", "int w9 = 0;", "(void)w9;"],
  ptr: ["w9", "int n9 = 0; int *w9 = &n9;", "++*w9;", "int w9 = 0;", "(void)w9;"], view: ["w9", "std::vector<int> n9(4); std::span<int> w9 = n9;", "++w9[0];", "std::vector<int> w9(4);", "(void)w9[0];"], fnobj: ["w9", "auto n9 = std::make_shared<int>(0); std::function<void()> w9 = [n9] { ++*n9; };", "w9();", "std::string w9;", "(void)w9.size();"],
  lambdaheld: ["w9", "auto n9 = std::make_shared<int>(0); auto w9 = [n9] { ++*n9; };", "w9();", "auto w9 = [] { return 1; };", "(void)w9();"], weak: ["w9, p", "auto p = std::make_shared<int>(0); std::weak_ptr<int> w9 = p;", "if (auto l = w9.lock()) ++*l;", `auto p = ${A1}; std::weak_ptr<std::atomic<int>> w9 = p;`, "if (auto l = w9.lock()) ++*l;"],
  optsptr: ["w9", "std::optional<std::shared_ptr<int>> w9 = std::make_shared<int>(0);", "if (w9) ++**w9;", `std::optional<std::shared_ptr<std::atomic<int>>> w9 = ${A1};`, "if (w9) ++**w9;"], tuplesptr: ["w9", "std::tuple<int, std::shared_ptr<int>> w9{1, std::make_shared<int>(0)};", "++*std::get<1>(w9);", "std::tuple<int, int> w9{1, 1};", "(void)std::get<1>(w9);"],
};
const SPAWNS: Record<string, string> = {
  two: "{ std::jthread t1([$C]() mutable { for (int i9 = 0; i9 < 200; i9++) { $A } }); std::jthread t2([$C]() mutable { for (int i9 = 0; i9 < 200; i9++) { $A } }); }",
  self: "{ std::jthread t1([$C]() mutable { for (int i9 = 0; i9 < 200; i9++) { $A } }); for (int i9 = 0; i9 < 200; i9++) { $A } }",
  named: "{ auto f9 = [$C]() mutable { for (int i9 = 0; i9 < 200; i9++) { $A } }; std::jthread t1(f9); std::jthread t2(f9); }",
  pooled: "{ std::vector<std::jthread> ts; for (int k9 = 0; k9 < 3; k9++) ts.emplace_back([$C]() mutable { for (int i9 = 0; i9 < 200; i9++) { $A } }); }",
};

type Judge = "asan" | "init" | "tsan";
interface Pair { id: string; bug: string; twin: string; judge?: Judge }
const pairs: Pair[] = [];
for (const [hn, [setup, X]] of Object.entries(HOMES)) for (const [kn, kill] of Object.entries(KILLS)) {
  const s = (t: string) => t.replaceAll("$X", X);
  for (const [tn, [take, use]] of Object.entries(TAKES)) pairs.push({ id: `${hn}/${tn}/${kn}`, bug: s(`${setup} ${take} ${kill} ${use}`), twin: s(`${setup} ${take} ${use} ${kill}`) });
  for (const [cn, [open, close]] of Object.entries(INSIDE)) pairs.push({ id: `${hn}/in-${cn}/${kn}`, bug: s(`${setup} ${open}${kill} ${N}${close}`), twin: s(`${setup} ${open}${N}${close} ${kill}`) });
  for (const [cn, [open, close]] of Object.entries(CALLEE)) pairs.push({ id: `${hn}/callee-${cn}/${kn}`, bug: s(`${setup} ${open}${kill}${close}`), twin: s(`${setup} ${open}sum++;${close} ${kill}`) });
}
for (const [fn, F] of Object.entries(FAMILIES)) for (const [hn, [setup, X]] of Object.entries(PLACES)) for (const [tn, [take, use]] of Object.entries(F.takes)) for (const [kn, kill] of Object.entries(F.kills)) for (const [on, [bug, twin]] of Object.entries(FLOWS)) {
  const s = (t: string) => setup.replaceAll("$T", F.type).replaceAll("$M", F.make) + " " + t.replaceAll("$B", take).replaceAll("$U", use).replaceAll("$K", kill).replaceAll("$X", X);
  pairs.push({ id: `${hn}/${fn}-${tn}/${fn}-${kn}/${on}`, bug: s(bug), twin: s(twin) });
}
for (const [vn, [V0, W, R, E]] of Object.entries(VARS)) for (const [on, [bug, twin]] of Object.entries(ORDERS)) {
  const s = (t: string) => t.replaceAll("$V", V0).replaceAll("$W", W).replaceAll("$R", R).replaceAll("$E", E);
  pairs.push({ id: `init/${vn}/${on}`, bug: s(bug), twin: s(twin), judge: "init" });
}
for (const [sn, [C, V0, A, V1, A1]] of Object.entries(SHARES)) for (const [pn, spawn] of Object.entries(SPAWNS)) {
  const s = (v: string, a: string) => v + " " + spawn.replaceAll("$C", C === "&n9" && !v ? "" : C).replaceAll("$A", a);
  pairs.push({ id: `race/${sn}/${pn}`, bug: s(V0, A), twin: s(V1, A1), judge: "tsan" });
}
const judgeOf = new Map(pairs.map((p) => ["bug:" + p.id, p.judge ?? "asan"]));
let r = (SEED * 2654435761) >>> 0 || 1;
const rnd = (n: number) => { r ^= r << 13; r >>>= 0; r ^= r >>> 17; r ^= r << 5; r >>>= 0; return r % n; };
const ALL = process.argv.includes("--all");
let sel = pairs.filter((p) => FILTER.test(p.id) && (ALL || !p.id.split("/").some((x) => BANNED.has(x))));
const possible = sel.length;
if (!ALL) { for (let i = sel.length - 1; i > 0; i--) { const j = rnd(i + 1); [sel[i], sel[j]] = [sel[j], sel[i]]; } sel = sel.slice(0, COUNT); }

const run = async (cmd: string[], env: Record<string, string> = {}, ms = 0) => {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe", env: { ...process.env, ...env } });
  const t = ms ? setTimeout(() => p.kill(9), ms) : null;
  const [out, err] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]); const code = await p.exited; if (t) clearTimeout(t);
  return { code, err, out };
};
async function pool<A>(xs: A[], n: number, f: (a: A, i: number) => Promise<void>) { let i = 0; await Promise.all(Array.from({ length: n }, async () => { while (i < xs.length) { const k = i++; await f(xs[k], k); } })); }
const std = ["-std=c++23", "-isysroot", SDK, "-isystem", join(SDK, "usr/include/c++/v1"), "-w", "-ferror-limit=0"];
const pre = join(OUT, "prelude.h"); writeFileSync(pre, "#pragma once\n" + PRELUDE);
{ const b = await run([CXX, ...std, "-fsafe-cxx", "-fsyntax-only", "-x", "c++", pre]); if (b.code) { console.log("prelude refused:\n" + b.err.split("\n").filter((l) => /error/.test(l)).join("\n")); process.exit(2); } }

// Many functions per file, one per line. An error can stop later checks in the file, so what is left after removing
// the refused functions is compiled again until nothing is refused.
const refused = new Map<string, string>(); let crashes = 0;
interface Fn { key: string; line: string }
const fns: Fn[] = sel.flatMap((p, i) => [{ key: "bug:" + p.id, line: `unsigned long bug${i}() { unsigned long sum = 0; ${p.bug} return sum; }` }, { key: "twin:" + p.id, line: `unsigned long twin${i}() { unsigned long sum = 0; ${p.twin} return sum; }` }]);
const chunks: Fn[][] = []; for (let i = 0; i < fns.length; i += 120) chunks.push(fns.slice(i, i + 120));
const accepted: Fn[][] = [];
// --unchecked: skip Safe C++ and judge every bug, which shows the judges see each kind of error.
const UNCHECKED = process.argv.includes("--unchecked");
await pool(chunks, JOBS, async (c, ci) => {
  let left = c; const f = join(OUT, `v${ci}.cpp`);
  for (;;) {
    writeFileSync(f, `#include "prelude.h"\n` + left.map((x) => x.line).join("\n") + "\n");
    const b = await run([CXX, ...std, UNCHECKED ? "-D__unsafe=" : "-fsafe-cxx", "-fsyntax-only", f]);
    if (/Stack dump|Assertion/.test(b.err)) { crashes++; console.log("compiler crash: " + f); return; }
    const bad = new Map<number, string>(); let elsewhere = "";
    // A diagnostic inside a header belongs to the function named by the notes that follow it.
    let open = "";
    for (const l of b.err.split("\n")) {
      const m = /^(.*?):(\d+):\d+: (error|note): (.*)/.exec(l); if (!m) { if (/error:/.test(l)) elsewhere = l; continue; }
      if (m[3] === "error") open = m[4];
      if (m[1] === f && open) { const n = +m[2] - 2; if (!bad.has(n)) bad.set(n, open); if (m[3] === "error") open = ""; }
    }
    if (b.code === 0) break;
    if (!bad.size) { console.log(`cannot place an error in ${f}: ${elsewhere || b.err.slice(0, 300)}`); process.exitCode = 2; return; }
    for (const [n, e] of bad) if (left[n]) refused.set(left[n].key, e);
    left = left.filter((_, i) => !bad.has(i));
  }
  accepted.push(left);
});
const ok = new Set(accepted.flat().map((x) => x.key));
const bugs = accepted.flat().filter((x) => x.key.startsWith("bug:"));
// Build what was accepted in one program without Safe C++, and run each function on its own.
const verdict = new Map<string, string>();
if (bugs.length) {
  const groups: [Judge, Fn[]][] = [];
  for (const j of ["asan", "init", "tsan"] as Judge[]) { const g = bugs.filter((x) => judgeOf.get(x.key) === j); for (let i = 0; i < g.length; i += 400) groups.push([j, g.slice(i, i + 400)]); }
  const flags: Record<Judge, string[][]> = { asan: [["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]], tsan: [["-fsanitize=thread"]], init: [["-ftrivial-auto-var-init=pattern"], ["-ftrivial-auto-var-init=zero"]] };
  await pool(groups, 2, async ([judge, g], gi) => {
    const f = join(OUT, `run${gi}.cpp`); const name = (x: Fn) => /unsigned long (\w+)\(/.exec(x.line)![1];
    writeFileSync(f, `#include "prelude.h"\n` + g.map((x) => x.line).join("\n") + `\nint main(int, char **a) { unsigned long r = 0; switch (std::atoi(a[1])) {\n` + g.map((x, i) => `case ${i}: r = ${name(x)}(); break;`).join("\n") + `\n} std::printf("%lu\\n", r); return 0; }\n`);
    const exes: string[] = [];
    for (const [k, fl] of flags[judge].entries()) {
      const exe = join(OUT, `run${gi}-${k}`); exes.push(exe);
      const b = await run([ASAN, "-std=c++2b", "-isysroot", SDK, "-w", ...fl, "-O0", f, "-o", exe]);
      if (b.code) { console.log("judge build failed: " + b.err.slice(0, 600)); process.exitCode = 2; return; }
    }
    await pool(g, 2, async (x, i) => {
      if (judge === "init") { // the heap too: MallocPreScribble fills new blocks with 0xAA
        const p = await run([exes[0], String(i)], { MallocPreScribble: "1" }, 10000), z = await run([exes[1], String(i)], {}, 10000);
        verdict.set(x.key, p.code || z.code ? `exit ${p.code}/${z.code}` : p.out === z.out ? "clean" : `reads unset memory: ${p.out.trim()} or ${z.out.trim()}`); return;
      }
      const e = await run([exes[0], String(i)], { ASAN_OPTIONS: "symbolize=0:detect_leaks=0:detect_stack_use_after_return=1", TSAN_OPTIONS: "symbolize=0" }, 20000);
      verdict.set(x.key, /(?:Address|Thread)Sanitizer: ([\w-]+(?: \w+)?)|runtime error: (.*)/.exec(e.err)?.[0] ?? (e.code ? `exit ${e.code}` : "clean"));
    });
  });
}
// An ordinary C++ error (no SCX code, not from the borrow checker) is a mistake in this generator, not a refusal.
const invalid = [...refused].filter(([k, e]) => k.startsWith("bug:") && !/SCX\d|Safe C\+\+|is not allowed; |later call may move or free|-Wlifetime-safety|later invalidated/.test(e));
if (invalid.length) { console.log(`${invalid.length} programs are not valid C++, e.g. ${invalid[0][0]}: ${invalid[0][1]}`); process.exitCode = 2; }
const notCxx = new Set(invalid.map(([k]) => k));
const holes = [...verdict].filter(([, v]) => v !== "clean"), tested = sel.filter((p) => ok.has("twin:" + p.id) && refused.has("bug:" + p.id) && !notCxx.has("bug:" + p.id)), untested = sel.filter((p) => refused.has("twin:" + p.id));
const tally = (xs: string[]) => { const m = new Map<string, number>(); for (const x of xs) m.set(x, (m.get(x) ?? 0) + 1); return [...m].sort((a, b) => b[1] - a[1]); };
writeFileSync(join(OUT, "results.json"), JSON.stringify(sel.map((p) => ({ id: p.id, bug: refused.get("bug:" + p.id) ?? verdict.get("bug:" + p.id), twin: refused.get("twin:" + p.id) ?? "accepted", src: p.bug })), null, 1));
console.log(`pairs ${sel.length} of ${possible}: tested ${tested.length}, untested ${untested.length} (twin refused), bug accepted and clean ${verdict.size - holes.length}, HOLES ${holes.length}, crashes ${crashes}`);
for (const [k, v] of holes.slice(0, 40)) console.log(`HOLE ${k.slice(4)}: ${v}`);
for (const axis of [0, 1, 2]) { const un = tally(untested.map((p) => p.id.split("/")[axis])), all = new Map(tally(sel.map((p) => p.id.split("/")[axis]))); console.log(`never tested, ${["home", "borrow", "change"][axis]}: ` + (un.filter(([k, n]) => n === all.get(k)).map(([k]) => k).join(" ") || "none")); }
console.log("why twins are refused:"); for (const [e, n] of tally(untested.map((p) => refused.get("twin:" + p.id)!.replace(/'[^']*'/g, "'…'").slice(0, 110))).slice(0, 14)) console.log(`  ${n}  ${e}`);
console.log("accepted and clean, by change: " + tally([...verdict].filter(([, v]) => v === "clean").map(([k]) => k.split("/").slice(1).join("/"))).slice(0, 12).map(([k, n]) => `${k} ${n}`).join(", "));
if (holes.length || crashes) process.exitCode = 1;
