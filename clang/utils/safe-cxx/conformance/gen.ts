// Generated conformance check of Safe C++ argument and value overlap against the rule proved in
// safe-c-lean/SafeCxx (callOk at a call, multiOk inside a value). Every program's expected verdict comes
// from the oracle below, never from the compiler. See README.md.
//
//   bun gen.ts [--check] [--filter REGEX] [--out DIR] [--jobs N] [--list]
//
// CXX (default: build.noindex/bin/clang++ of this checkout) is the Safe C++ compiler, run with
// -fsafe-cxx -fsyntax-only. ASAN_CXX (default Homebrew clang++) builds each false accept as plain C++
// with -DBODY (callee bodies and main) under ASan to see whether it is a real memory error.
import { mkdirSync, writeFileSync, existsSync } from "node:fs";
import { join, resolve } from "node:path";
import { cpus, tmpdir } from "node:os";

const argv = process.argv.slice(2);
const opt = (k: string) => {
  const i = argv.indexOf(k);
  return i >= 0 ? argv[i + 1] : undefined;
};
const CHECK = argv.includes("--check");
const LIST = argv.includes("--list");
const FILTER = opt("--filter") ? new RegExp(opt("--filter")!) : null;
const OUT = resolve(opt("--out") ?? join(tmpdir(), "safe-cxx-conformance"));
const JOBS = Number(opt("--jobs") ?? Math.max(2, Math.floor(cpus().length / 2)));
const ROOT = resolve(import.meta.dir, "../../../..");
const CXX = process.env.CXX ?? join(ROOT, "build.noindex/bin/clang++");
const ASAN_CXX = process.env.ASAN_CXX ?? "/opt/homebrew/opt/llvm/bin/clang++";

// ---------------------------------------------------------------------------------------------
// Element types. `owns` mirrors ElemKind.owns: what a borrow points to may own memory (a write there
// may move or free something below it). Node owns (its children vector); int owns nothing.

type T = "Node" | "int";
const OWNS: Record<T, boolean> = { Node: true, int: false };
const MK: Record<T, string> = { Node: "mk()", int: "std::vector<int>(4, 1)" };

// Two borrows' sources. Overlap is rule 3 (mayOv) on their loans: one base, one path a prefix of the
// other up to the first `*`. roots / roots / roots[0].children all start with roots.*; other is a
// different base.
type Data = { id: string; a: string; b: string; overlap: boolean; types: T[] };
const DATA: Data[] = [
  { id: "same", a: "roots", b: "roots", overlap: true, types: ["Node", "int"] },
  { id: "parent-child", a: "roots", b: "roots[0].children", overlap: true, types: ["Node"] },
  { id: "child-parent", a: "roots[0].children", b: "roots", overlap: true, types: ["Node"] },
  { id: "disjoint", a: "roots", b: "other", overlap: false, types: ["Node", "int"] },
];

// ---------------------------------------------------------------------------------------------
// Carriers: how one argument wraps its borrow. `mut` is Arg.mutable in Lean: its parameter kind can
// write (non-const reference, writable view however it is passed, a container whose elements are
// writable views). At a call, rule 5 compares a mutable argument with every other argument whatever
// either one owns (callOk uses `mutable`, not `moves`).

type Carrier = {
  id: string;
  mut: boolean;
  ty: (t: T) => string;
  decl: (n: string, src: string, t: T) => string;
  arg: (n: string, src: string, t: T) => string;
  view: (p: string) => string; // what the callee body writes or reads through
  vec?: boolean; // the parameter names the container itself
  ban?: string; // rejected by another rule regardless of overlap (category)
};

const carriers: Carrier[] = [];
const C = (c: Carrier) => carriers.push(c);
const X = (t: T, m: boolean) => (m ? t : `const ${t}`);

C({ id: "vec&", mut: true, ty: (t) => `std::vector<${t}>&`, decl: () => "", arg: (_, s) => s, view: (p) => p, vec: true });
C({ id: "const-vec&", mut: false, ty: (t) => `const std::vector<${t}>&`, decl: () => "", arg: (_, s) => s, view: (p) => p, vec: true });
for (const m of [true, false]) {
  const k = m ? "span" : "span-const";
  C({ id: k, mut: m, ty: (t) => `std::span<${X(t, m)}>`, decl: () => "", arg: (_, s, t) => `std::span<${X(t, m)}>(${s})`, view: (p) => p });
  for (const [pass, q] of [["&", ""], ["const&", "const "]] as const)
    C({
      id: `${k}${pass}`,
      // const span<T>& still writes through: judged by what it points at.
      mut: m,
      ty: (t) => `${q}std::span<${X(t, m)}>&`,
      decl: (n, s, t) => `std::span<${X(t, m)}> ${n}(${s});`,
      arg: (n) => n,
      view: (p) => p,
    });
  const holders: [string, (s: string) => string, (n: string, s: string, t: T, sp: string) => string, (p: string) => string, string?][] = [
    ["vector", (sp) => `std::vector<${sp}>`, (n, s, _t, sp) => `std::vector<${sp}> ${n}; ${n}.push_back(${sp}(${s}));`, (p) => `${p}[0]`],
    ["array", (sp) => `std::array<${sp}, 1>`, (n, s, _t, sp) => `std::array<${sp}, 1> ${n}{${sp}(${s})};`, (p) => `${p}[0]`],
    ["optional", (sp) => `std::optional<${sp}>`, (n, s, _t, sp) => `std::optional<${sp}> ${n}{${sp}(${s})};`, (p) => `(*${p})`],
    // The second view borrows a fresh object, so the pair itself passes the overlap rule.
    ["pair", (sp) => `std::pair<${sp}, ${sp}>`, (n, s, t, sp) => `std::vector<${t}> z${n} = ${MK[t]}; std::pair<${sp}, ${sp}> ${n}{${sp}(${s}), ${sp}(z${n})};`, (p) => `${p}.first`, "borrow-in-class"],
    ["tuple", (sp) => `std::tuple<${sp}, ${sp}>`, (n, s, t, sp) => `std::vector<${t}> z${n} = ${MK[t]}; std::tuple<${sp}, ${sp}> ${n}{${sp}(${s}), ${sp}(z${n})};`, (p) => `std::get<0>(${p})`, "borrow-in-class"],
    ["variant", (sp) => `std::variant<${sp}, int>`, (n, s, _t, sp) => `std::variant<${sp}, int> ${n}{${sp}(${s})};`, (p) => `std::get<0>(${p})`, "borrow-in-class"],
  ];
  for (const [h, ty, decl, view, ban] of holders)
    for (const [pass, pre, suf] of [["", "", ""], ["&", "", "&"], ["const&", "const ", "&"]] as const)
      C({
        id: `${h}<${k}>${pass}`,
        mut: m,
        ty: (t) => `${pre}${ty(`std::span<${X(t, m)}>`)}${suf}`,
        decl: (n, s, t) => decl(n, s, t, `std::span<${X(t, m)}>`),
        arg: (n) => n,
        view,
        ban,
      });
  // A [[gsl::Pointer]] view class whose one field is a writable (VW) or const (VR) view.
  const vc = m ? "VW" : "VR";
  for (const [pass, pre, suf] of [["", "", ""], ["&", "", "&"], ["const&", "const ", "&"]] as const)
    C({
      id: `${vc}${pass}`,
      mut: m,
      ty: (t) => `${pre}${vc}_${t}${suf}`,
      decl: (n, s, t) => `${vc}_${t} ${n}{std::span<${X(t, m)}>(${s})};`,
      arg: (n) => n,
      view: (p) => `${p}.s()`,
    });
}
// std::reference_wrapper: a reference by value, writable unless it wraps a const object.
for (const m of [true, false])
  C({
    id: m ? "ref_wrapper<vec>" : "ref_wrapper<const-vec>",
    mut: m,
    ty: (t) => `std::reference_wrapper<${m ? "" : "const "}std::vector<${t}>>`,
    decl: () => "",
    arg: (_, s) => `std::${m ? "ref" : "cref"}(${s})`,
    view: (p) => `${p}.get()`,
    vec: true,
    ban: "not-on-library-list",
  });
const CORE = new Set(["vec&", "const-vec&", "span", "span-const"]);

// ---------------------------------------------------------------------------------------------
// Program text.

const HEADER = `#include <algorithm>
#include <array>
#include <functional>
#include <future>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>
struct Node { std::vector<Node> children; int value{}; };
// Three levels, so a write at any depth frees something a borrow below it may point to.
inline std::vector<Node> mk() {
  std::vector<Node> r(2);
  for (Node& n : r) { n.children.resize(2); for (Node& c : n.children) c.children.resize(2); }
  return r;
}
`;
const viewClasses = (t: T) =>
  ["VW", "VR"]
    .map((vc) => {
      const sp = `std::span<${X(t, vc === "VW")}>`;
      return `class [[gsl::Pointer]] ${vc}_${t} { ${sp} s_; public: explicit ${vc}_${t}(${sp} s) : s_(s) {} ${sp} s() const { return s_; } };\n`;
    })
    .join("");

// Only in the ASan build: K keeps pointers at every depth of what a borrow reaches, W frees below
// what it writes through, U reads what K kept.
const BODY_HELPERS = `#ifdef BODY
static volatile int sink;
struct Keep { const Node* n[3]{}; const int* i{}; };
inline void K(Keep& k, std::span<const Node> r) {
  if (r.empty()) return; k.n[0] = &r[0];
  if (r[0].children.empty()) return; k.n[1] = &r[0].children[0];
  if (r[0].children[0].children.empty()) return; k.n[2] = &r[0].children[0].children[0];
}
inline void K(Keep& k, std::span<const int> r) { if (!r.empty()) k.i = &r[0]; }
inline void U(const Keep& k) { for (auto* p : k.n) if (p) sink = sink + p->value; if (k.i) sink = sink + *k.i; }
inline void Wv(std::vector<Node>& v) { v = std::vector<Node>(100); }
inline void Wv(std::vector<int>& v) { v = std::vector<int>(100); }
inline void Ws(std::span<Node> s) { if (!s.empty()) s[0] = Node{std::vector<Node>(100)}; }
inline void Ws(std::span<int> s) { if (!s.empty()) s[0] = 5; }
#endif
`;
const MAIN = `#ifdef BODY\nint main() { test(); return 0; }\n#endif\n`;
const setup = (t: T) => `  std::vector<${t}> roots = ${MK[t]};\n  std::vector<${t}> other = ${t === "int" ? "std::vector<int>(4, 2)" : "mk()"};\n`;
const writeVia = (c: { vec?: boolean; view: (p: string) => string }, p: string) => `${c.vec ? "Wv" : "Ws"}(${c.view(p)});`;

type Prog = {
  id: string;
  family: string;
  src: string;
  expect: "accept" | "refuse";
  why: string; // which part of the oracle decided
  ban?: string; // another rule rejects this shape outright (expected refuse for that reason)
};
const progs: Prog[] = [];

// Lean callOk on a list of arguments: no pair where one is mutable and their loans may overlap.
function callOk(args: { mut: boolean; loans: string[] }[], ov: (x: string, y: string) => boolean) {
  for (let i = 0; i < args.length; i++)
    for (let j = i + 1; j < args.length; j++) {
      const a = args[i], b = args[j];
      const o = a.loans.some((l) => b.loans.some((m) => ov(l, m)));
      if (o && (a.mut || b.mut)) return false;
    }
  return true;
}
// Lean multiOk: callOk with "can write" read as moves = mutable && owns.
const multiOk = (es: { mut: boolean; owns: boolean; loans: string[] }[], ov: (x: string, y: string) => boolean) =>
  callOk(es.map((e) => ({ mut: e.mut && e.owns, loans: e.loans })), ov);

// --- Family 1: two carriers at a call to a function declared with those parameters. -------------
for (const c1 of carriers)
  for (const c2 of carriers) {
    if (!(CORE.has(c1.id) || CORE.has(c2.id) || c1 === c2)) continue;
    for (const d of DATA)
      for (const t of d.types) {
        // Each argument's loans: "A"/"B" for the data borrow, "z" for the pair's private second view
        // (each pair has its own fresh object, so a "z" loan overlaps nothing in the other argument).
        const pairLoans = (c: Carrier, l: string) => (/^(pair|tuple)</.test(c.id) ? [l, "z"] : [l]);
        const ov = (x: string, y: string) => (x === "z" || y === "z" ? false : x === y || d.overlap);
        const ok = callOk([{ mut: c1.mut, loans: pairLoans(c1, "A") }, { mut: c2.mut, loans: pairLoans(c2, "B") }], ov);
        // Callee body (ASan build only): write through a writable parameter, keep and read through the other.
        let body = "{ Keep k{}; ";
        if (c1.mut) body += `K(k, ${c2.view("b")}); ${writeVia(c1, "a")} `;
        else if (c2.mut) body += `K(k, ${c1.view("a")}); ${writeVia(c2, "b")} `;
        else body += `K(k, ${c1.view("a")}); K(k, ${c2.view("b")}); `;
        body += "U(k); }";
        const sig = `void f(${c1.ty(t)} a, ${c2.ty(t)} b)`;
        const src =
          HEADER + viewClasses(t) + BODY_HELPERS +
          `#ifdef BODY\n${sig} ${body}\n#else\n${sig};\n#endif\n` +
          `void test() {\n${setup(t)}  ${c1.decl("x1", d.a, t)}\n  ${c2.decl("x2", d.b, t)}\n  f(${c1.arg("x1", d.a, t)}, ${c2.arg("x2", d.b, t)});\n}\n` + MAIN;
        const ban = c1.ban ?? c2.ban;
        progs.push({
          id: `call/${c1.id},${c2.id}/${t}/${d.id}`,
          family: "call",
          src,
          expect: ok && !ban ? "accept" : "refuse",
          why: ok ? (ban ? `banned:${ban}` : "callOk") : "callOk: mutable argument overlaps another",
          ban,
        });
      }
  }

// --- Family 2: one value built from two borrows (multiOk), then handed to a function. -----------
type Builder = { id: string; homo: boolean; decl: (x1: string, x2: string, a: string, b: string) => string; ty: (x1: string, x2: string) => string; e: [string, string]; ban?: string };
const builders: Builder[] = [
  { id: "push_back", homo: true, ty: (x) => `std::vector<${x}>`, decl: (x, _y, a, b) => `std::vector<${x}> v; v.push_back(${x}(${a})); v.push_back(${x}(${b}));`, e: ["v[0]", "v[1]"] },
  { id: "braced-vector", homo: true, ty: (x) => `std::vector<${x}>`, decl: (x, _y, a, b) => `std::vector<${x}> v{${x}(${a}), ${x}(${b})};`, e: ["v[0]", "v[1]"], ban: "initializer-list-of-views" },
  { id: "array", homo: true, ty: (x) => `std::array<${x}, 2>`, decl: (x, _y, a, b) => `std::array<${x}, 2> v{${x}(${a}), ${x}(${b})};`, e: ["v[0]", "v[1]"] },
  { id: "pair", homo: false, ty: (x, y) => `std::pair<${x}, ${y}>`, decl: (x, y, a, b) => `std::pair<${x}, ${y}> v{${x}(${a}), ${y}(${b})};`, e: ["v.first", "v.second"], ban: "borrow-in-class" },
  { id: "view-class", homo: false, ty: () => "W2", decl: (x, y, a, b) => `W2 v{${x}(${a}), ${y}(${b})};`, e: ["v.a()", "v.b()"] },
];
for (const bl of builders)
  for (const [m1, m2] of [[true, true], [false, false], [true, false], [false, true]] as const) {
    if (bl.homo && m1 !== m2) continue;
    for (const d of DATA)
      for (const t of d.types) {
        const x1 = `std::span<${X(t, m1)}>`, x2 = `std::span<${X(t, m2)}>`;
        const ok = multiOk([{ mut: m1, owns: OWNS[t], loans: ["A"] }, { mut: m2, owns: OWNS[t], loans: ["B"] }], (x, y) => x === y || d.overlap);
        const w2 = `class [[gsl::Pointer]] W2 { ${x1} a_; ${x2} b_; public: W2(${x1} a, ${x2} b) : a_(a), b_(b) {} ${x1} a() const { return a_; } ${x2} b() const { return b_; } };\n`;
        const ty = bl.ty(x1, x2);
        const [e0, e1] = bl.e;
        let body = "{ Keep k{}; ";
        if (m1) body += `K(k, ${e1}); Ws(${e0}); `;
        else if (m2) body += `K(k, ${e0}); Ws(${e1}); `;
        else body += `K(k, ${e0}); K(k, ${e1}); `;
        body += "U(k); }";
        const sig = `void consume(const ${ty}& v)`;
        const src =
          HEADER + (bl.id === "view-class" ? w2 : "") + BODY_HELPERS +
          `#ifdef BODY\n${sig} ${body}\n#else\n${sig};\n#endif\n` +
          `void test() {\n${setup(t)}  ${bl.decl(x1, x2, d.a, d.b)}\n  consume(v);\n}\n` + MAIN;
        progs.push({
          id: `value/${bl.id}/${m1 ? "mut" : "const"},${m2 ? "mut" : "const"}/${t}/${d.id}`,
          family: "value",
          src,
          expect: ok && !bl.ban ? "accept" : "refuse",
          why: ok ? (bl.ban ? `banned:${bl.ban}` : "multiOk") : "multiOk: element that moves memory overlaps another",
          ban: bl.ban,
        });
      }
  }

// --- Family 3: a lambda capturing by reference, given straight to a standard algorithm. ---------
// The algorithm iterates B; the lambda captures A's variable. A changing capture is a mutable argument
// (it may grow A); the range is mutable if the lambda takes its element by non-const reference.
for (const alg of ["for_each", "ranges::for_each"])
  for (const changes of [true, false])
    for (const pm of [true, false])
      for (const d of DATA)
        for (const t of d.types) {
          const ok = callOk([{ mut: changes, loans: ["A"] }, { mut: pm, loans: ["B"] }], (x, y) => x === y || d.overlap);
          const val = (e: string) => (t === "Node" ? `${e}.value` : e);
          const big = t === "Node" ? "Node{std::vector<Node>(100)}" : "5";
          const param = pm ? `${t}& x` : `const ${t}& x`;
          const lbody = changes
            ? `${d.a}.resize(${d.a}.size() + 100); acc += ${val("x")};`
            : `${pm ? `x = ${big}; ` : ""}if (!${d.a}.empty()) acc += ${val(`${d.a}[0]`)};`;
          const lam = `[&](${param}) { ${lbody} }`;
          const call = alg === "for_each" ? `std::for_each(${d.b}.begin(), ${d.b}.end(), ${lam});` : `std::ranges::for_each(${d.b}, ${lam});`;
          const src = HEADER + `void test() {\n${setup(t)}  int acc = 0;\n  ${call}\n  (void)acc;\n}\n` + MAIN;
          progs.push({
            id: `capture/${alg}/${changes ? "changes" : "reads"},${pm ? "elem&" : "elem-const&"}/${t}/${d.id}`,
            family: "capture",
            src,
            expect: ok ? "accept" : "refuse",
            why: ok ? "callOk" : "callOk: changing capture or written range overlaps the other",
          });
        }

// --- Family 4: a callable handed to an algorithm that may call it with one object twice. --------
// Oracle: refused iff the callable takes >= 2 parameters (a pack counts as >= 2) and one of them can
// write memory-owning data: a writable reference to an owning type, or a writable view of owning
// elements (by value or by any reference: a const span<Node>& still writes through).
type E = "Node" | "int" | "std::span<Node>" | "std::span<int>" | "std::span<const Node>";
const ELEMS: E[] = ["Node", "int", "std::span<Node>", "std::span<int>", "std::span<const Node>"];
const isView = (e: E) => e.startsWith("std::span");
const viewOwnsWritable = (e: E) => e === "std::span<Node>";
type PK = "val" | "ref" | "cref";
// Can a parameter of this kind write memory-owning data?
const writesOwning = (e: E, k: PK) => (isView(e) ? viewOwnsWritable(e) : k === "ref" && OWNS[e as T]);
// Can the body write through it (to run the ASan build)? A by-value Node is a copy.
const canWrite = (e: E, k: PK) => (isView(e) ? e !== "std::span<const Node>" : k === "ref");
const ptype = (e: E, k: PK) => (k === "val" ? e : k === "ref" ? `${e}&` : `const ${e}&`);
// keep / write / read statements per element type, for parameter names p (written) and q (kept).
const KEEP: Record<E, (q: string) => string> = {
  Node: (q) => `const Node& k = ${q}.children[0];`,
  int: (q) => `const int& k = ${q};`,
  "std::span<Node>": (q) => `const Node& k = ${q}[0].children[0];`,
  "std::span<int>": (q) => `const int& k = ${q}[0];`,
  "std::span<const Node>": (q) => `const Node& k = ${q}[0].children[0];`,
};
const WRITE: Record<E, (p: string) => string> = {
  Node: (p) => `${p}.children = std::vector<Node>(100);`,
  int: (p) => `${p} = 5;`,
  "std::span<Node>": (p) => `${p}[0].children = std::vector<Node>(100);`,
  "std::span<int>": (p) => `${p}[0] = 5;`,
  "std::span<const Node>": () => "",
};
const READ: Record<E, string> = { Node: "k.value", int: "k", "std::span<Node>": "k.value", "std::span<int>": "k", "std::span<const Node>": "k.value" };
// 64 elements: small ranges take paths (sorting networks) that never hand one element twice.
const rangeSetup = (e: E) => {
  if (e === "Node") return "std::vector<Node> r(64); for (Node& n : r) n.children = mk();";
  if (e === "int") return "std::vector<int> r(64, 1);";
  const base = e.includes("int") ? "std::vector<int>" : "std::vector<Node>";
  const mk = e.includes("int") ? "std::vector<int>(4, 1)" : "mk()";
  // Different bases, so r itself passes the overlap rule.
  return `std::vector<${base}> bases; for (int i = 0; i < 64; i++) bases.push_back(${mk}); std::vector<${e}> r; for (${base}& x : bases) r.push_back(${e}(x));`;
};
// A second range given only by its start is refused by its own rule, so equal and transform use the
// ranges forms; inner_product has none and is expected refused for that reason.
const ALGS: { id: string; ret: "bool" | "int"; call: (f: string) => string; ban?: string }[] = [
  { id: "ranges::equal", ret: "bool", call: (f) => `(void)std::ranges::equal(r, r, ${f});` },
  { id: "sort", ret: "bool", call: (f) => `std::sort(r.begin(), r.end(), ${f});` },
  { id: "nth_element", ret: "bool", call: (f) => `std::nth_element(r.begin(), r.begin() + 32, r.end(), ${f});` },
  { id: "ranges::transform", ret: "int", call: (f) => `std::vector<int> out(r.size()); std::ranges::transform(r, r, out.begin(), ${f});` },
  { id: "inner_product", ret: "int", call: (f) => `(void)std::inner_product(r.begin(), r.end(), r.begin(), 0, std::plus<>(), ${f});`, ban: "second-range-by-start" },
];
type Callable = { id: string; params: [string, string]; kinds: [PK, PK]; form: "fnptr" | "lambda" | "generic" | "pack" };
const PKS: PK[] = ["val", "ref", "cref"];
const GEN: Record<string, PK> = { auto: "val", "auto&": "ref", "const auto&": "cref", "auto&&": "ref" };
for (const e of ELEMS)
  for (const alg of ALGS) {
    const cs: Callable[] = [];
    for (const k1 of PKS) for (const k2 of PKS) for (const form of ["fnptr", "lambda"] as const)
      cs.push({ id: `${form}(${k1},${k2})`, params: [ptype(e, k1), ptype(e, k2)], kinds: [k1, k2], form });
    for (const [g1, g2] of [["auto", "auto"], ["auto&", "auto&"], ["const auto&", "const auto&"], ["auto&&", "auto&&"], ["auto&", "const auto&"], ["const auto&", "auto&"]])
      cs.push({ id: `generic(${g1},${g2})`, params: [g1, g2], kinds: [GEN[g1], GEN[g2]], form: "generic" });
    for (const g of ["auto", "auto&", "const auto&"])
      cs.push({ id: `pack(${g}...)`, params: [g, g], kinds: [GEN[g], GEN[g]], form: "pack" });
    for (const c of cs) {
      const refuse = c.kinds.some((k) => writesOwning(e, k));
      // Body: keep a reference through one parameter, write through the other, read what was kept.
      const [w, kp] = canWrite(e, c.kinds[0]) ? ["a", "b"] : canWrite(e, c.kinds[1]) ? ["b", "a"] : [null, "b"];
      const body = `${KEEP[e](kp)} ${w ? WRITE[e](w) : ""} return ${alg.ret === "bool" ? `${READ[e]} < 0` : READ[e]};`;
      let pre = "", f = "";
      if (c.form === "fnptr") {
        pre = `${alg.ret} F(${c.params[0]} a, ${c.params[1]} b) { ${body} }\n`;
        f = "F"; // &F is refused by the address-of rule; the name decays to the same pointer
      } else if (c.form === "pack") {
        // The pack forwards to a two-parameter function with the same kinds.
        const tk = (k: PK) => ptype(e, k);
        pre = `${alg.ret} F(${tk(c.kinds[0])} a, ${tk(c.kinds[1])} b) { ${body} }\n`;
        f = `[](${c.params[0]}... xs) { return F(xs...); }`;
      } else {
        f = `[](${c.params[0]} a, ${c.params[1]} b) -> ${alg.ret} { ${body} }`;
      }
      const src = HEADER + pre + `void test() {\n  ${rangeSetup(e)}\n  ${alg.call(f)}\n}\n` + MAIN;
      // A named function's non-const reference to a view is refused by its own rule.
      const ban = alg.ban ?? (isView(e) && c.kinds.includes("ref") ? "non-const-ref-to-view" : undefined);
      progs.push({
        id: `twice/${alg.id}/${c.id}/${e.replace(/std::|[<> ]/g, (m) => (m === " " ? "_" : m === "<" ? "(" : m === ">" ? ")" : ""))}`,
        family: "twice",
        src,
        expect: refuse || ban ? "refuse" : "accept",
        why: refuse ? "callable: >= 2 parameters, one writes memory-owning data" : ban ? `banned:${ban}` : "callable: no parameter writes memory-owning data",
        ban,
      });
    }
  }

// --- Family 5: two views handed on through a library wrapper, or iterated together. -------------
// Each is two arguments of rule 5 (the views the wrapper forwards to use2, or the two elements a zip
// gives at once): refused iff the views are writable and their data may overlap. A wrapper that keeps
// the views in a class object of its own is refused by the borrow-in-class rule whatever the data.
const WRAPS: { id: string; stmt: (v: string, a: string, b: string, t: T, m: boolean) => string; ban?: string }[] = [
  { id: "apply(make_tuple)", stmt: (v, a, b) => `std::apply(use2, std::make_tuple(${v}(${a}), ${v}(${b})));`, ban: "borrow-in-class" },
  { id: "bind", stmt: (v, a, b) => `auto g = std::bind(use2, ${v}(${a}), ${v}(${b})); g();`, ban: "borrow-in-class" },
  { id: "function", stmt: (v, a, b) => `std::function<void(${v}, ${v})> g = use2; g(${v}(${a}), ${v}(${b}));` },
  { id: "thread", stmt: (v, a, b) => `std::thread th(use2, ${v}(${a}), ${v}(${b})); th.join();`, ban: "not-on-library-list" },
  { id: "async", stmt: (v, a, b) => `auto fu = std::async(use2, ${v}(${a}), ${v}(${b})); fu.get();`, ban: "not-on-library-list" },
  { id: "optional-twice", stmt: (v, a, b) => `t2(${v}(${a}), ${v}(${b}));` },
  ...["zip"].map((z) => ({
    id: `views::${z}`,
    ban: "range-for-iterator-holds-borrow",
    stmt: (v: string, a: string, b: string, t: T, m: boolean) => {
      const keep = t === "Node" ? "const Node& k = b.children[0];" : "const int& k = b;";
      const write = !m ? "" : t === "Node" ? " a.children = std::vector<Node>(100);" : " a = 5;";
      const read = t === "Node" ? "k.value" : "k";
      return `int acc = 0; for (auto [a, b] : std::views::${z}(${v}(${a}), ${v}(${b}))) { ${keep}${write} acc += ${read}; } (void)acc;`;
    },
  })),
];
for (const w of WRAPS)
  for (const m of [true, false])
    for (const d of DATA)
      for (const t of d.types) {
        const ok = callOk([{ mut: m, loans: ["A"] }, { mut: m, loans: ["B"] }], (x, y) => x === y || d.overlap);
        const v = `std::span<${X(t, m)}>`;
        const sig = `void use2(${v} a, ${v} b)`;
        const body = `{ Keep k{}; K(k, b); ${m ? "Ws(a); " : ""}U(k); }`;
        const src =
          HEADER + BODY_HELPERS +
          `#ifdef BODY\n${sig} ${body}\n#else\n${sig};\n#endif\n` +
          `void t2(std::optional<${v}> a, std::optional<${v}> b) { use2(*a, *b); }\n` +
          `void test() {\n${setup(t)}  ${w.stmt(v, d.a, d.b, t, m)}\n}\n` + MAIN;
        progs.push({
          id: `wrap/${w.id}/${m ? "span" : "span-const"}/${t}/${d.id}`,
          family: "wrap",
          src,
          expect: ok && !w.ban ? "accept" : "refuse",
          why: ok ? (w.ban ? `banned:${w.ban}` : "callOk") : "callOk: two writable views that overlap",
          ban: w.ban,
        });
      }

// ---------------------------------------------------------------------------------------------
// Run.

const sel = progs.filter((p) => !FILTER || FILTER.test(p.id));
if (LIST) {
  for (const p of sel) console.log(`${p.expect}\t${p.id}`);
  process.exit(0);
}
mkdirSync(OUT, { recursive: true });
// Spell out & and the template brackets so different ids never share a file.
const fname = (p: Prog) =>
  join(OUT, p.id.replace(/&/g, "R").replace(/</g, "(").replace(/>/g, ")").replace(/[^A-Za-z0-9_.,()-]+/g, "_") + ".cpp");
const sdk = (await Bun.$`xcrun --show-sdk-path`.quiet().nothrow().text()).trim();
const sysroot = sdk ? ["-isysroot", sdk] : [];

async function run(cmd: string[]) {
  const pr = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe" });
  const [out, err] = await Promise.all([new Response(pr.stdout).text(), new Response(pr.stderr).text()]);
  return { code: await pr.exited, out, err };
}
async function pool<A>(items: A[], fn: (a: A) => Promise<void>) {
  let i = 0;
  await Promise.all(Array.from({ length: JOBS }, async () => { while (i < items.length) await fn(items[i++]); }));
}

// Messages of the overlap and invalidation rules (rules 4 and 5 and the value overlap rule). Any
// other first error is a different rule refusing the shape.
const OVERLAP_RE = /overlaps|may move or free|move or free|changes '|not followed|more than one|twice|same object|while it (runs|iterates)|may change what it captures|two writable/;
const strip = (s: string) => s.replace(/'[^']*'/g, "'_'");

type Res = Prog & { got: "accept" | "refuse"; err?: string; asan?: string };
const results: Res[] = [];
await pool(sel, async (p) => {
  const f = fname(p);
  writeFileSync(f, p.src);
  const r = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-fsyntax-only", f]);
  // The message only: the file path holds family names that would match OVERLAP_RE.
  const firstErr = (r.err.split("\n").find((l) => l.includes("error:")) ?? "").replace(/^.*?error: /, "").trim();
  if (r.code !== 0 && !firstErr) throw new Error(`compiler failed without an error on ${f}:\n${r.err}`);
  results.push({ ...p, got: r.code === 0 ? "accept" : "refuse", err: firstErr || undefined });
});

// ASan every false accept, built as plain C++ with the callee bodies and main.
const falseAccepts = results.filter((r) => r.got === "accept" && r.expect === "refuse");
await pool(falseAccepts, async (r) => {
  const f = fname(r), exe = f.replace(/\.cpp$/, ".asan");
  const b = await run([ASAN_CXX, "-std=c++23", ...sysroot, "-DBODY", "-fsanitize=address", "-g", "-O0", f, "-o", exe]);
  if (b.code !== 0) { r.asan = `build failed: ${(b.err.split("\n").find((l) => l.includes("error")) ?? "").trim()}`; return; }
  const x = await run([exe]);
  const m = x.err.match(/AddressSanitizer: ([\w-]+)/);
  r.asan = m ? `ASan ${m[1]}` : x.code === 0 ? "clean" : `exit ${x.code}`;
});

results.sort((a, b) => a.id.localeCompare(b.id));
const match = results.filter((r) => r.got === r.expect);
const falseRefuse = results.filter((r) => r.got === "refuse" && r.expect === "accept");
const pad = (s: string | number, n: number) => String(s).padEnd(n);
console.log(`\n${pad("family", 10)}${pad("programs", 10)}${pad("match", 8)}${pad("false-accept", 14)}false-refuse`);
for (const fam of ["call", "value", "capture", "twice", "wrap", "all"]) {
  const rs = fam === "all" ? results : results.filter((r) => r.family === fam);
  if (!rs.length) continue;
  console.log(`${pad(fam, 10)}${pad(rs.length, 10)}${pad(rs.filter((r) => r.got === r.expect).length, 8)}${pad(rs.filter((r) => r.got === "accept" && r.expect === "refuse").length, 14)}${rs.filter((r) => r.got === "refuse" && r.expect === "accept").length}`);
}
if (falseAccepts.length) {
  console.log(`\nFALSE-ACCEPT (${falseAccepts.length}):`);
  for (const r of falseAccepts) console.log(`  ${pad(r.asan ?? "", 34)}${r.id}  [${r.why}]`);
}
if (falseRefuse.length) {
  const groups = new Map<string, Res[]>();
  for (const r of falseRefuse) {
    const k = `${OVERLAP_RE.test(r.err ?? "") ? "overlap rule" : "another rule"}: ${strip(r.err ?? "")}`;
    groups.set(k, [...(groups.get(k) ?? []), r]);
  }
  console.log(`\nFALSE-REFUSE (${falseRefuse.length}), by first error:`);
  for (const [k, rs] of [...groups].sort((a, b) => b[1].length - a[1].length)) {
    console.log(`  ${pad(rs.length, 5)}${k}`);
    for (const r of rs.slice(0, 4)) console.log(`         e.g. ${r.id}`);
  }
}
// Expected refusals by another rule: say whether that rule is what refused them.
const banned = results.filter((r) => r.ban && r.got === "refuse" && !OVERLAP_RE.test(r.err ?? ""));
if (banned.length) console.log(`\nrefused by another rule as expected (${banned.map((b) => b.ban).filter((v, i, a) => a.indexOf(v) === i).join(", ")}): ${banned.length}`);
writeFileSync(join(OUT, "results.json"), JSON.stringify(results.map(({ src, ...r }) => r), null, 1));
console.log(`\nprograms and results.json in ${OUT}`);
if (CHECK && falseAccepts.length) process.exit(1);
