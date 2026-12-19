// Generated conformance check of Safe C++ argument and value overlap against the rule proved in
// safe-c-lean/SafeCxx (callOk at a call, multiOk inside a value). Every program's expected verdict comes
// from the oracle below, never from the compiler; the model family alone compares two compiler
// verdicts (a library call and a checked model of its body). See README.md.
//
//   bun gen.ts [--check] [--family NAME] [--filter REGEX] [--out DIR] [--jobs N] [--list] [--refresh-libmembers]
//
// CXX (default: build.noindex/bin/clang++ of this checkout) is the Safe C++ compiler, run with
// -fsafe-cxx -fsyntax-only. ASAN_CXX (default Homebrew clang++) builds each false accept as plain C++
// with -DBODY (callee bodies and main) under ASan to see whether it is a real memory error.
import { mkdirSync, writeFileSync, existsSync, rmSync } from "node:fs";
import { join, resolve } from "node:path";
import { cpus, tmpdir } from "node:os";
import { extractLibMembers, writeSnapshot, libMemberPrograms, INCLUDES as LM_INCLUDES } from "./libmembers.ts";
import { nestedPrograms, selfTest as nestedSelfTest, NESTED_INCLUDES, type NestedProg } from "./nested.ts";
import { familyPrograms, FAMILY_FLOORS, FAM_INCLUDES } from "./families.ts";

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
  known?: string; // a known over-strict refusal (libmembers): reported apart, not as FALSE-REFUSE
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

// --- Family 6: a library call against a checked model of the algorithm's body. -----------------
// The unchecked library calls the user's callable where no checked call site sees the arguments, so
// aliasing the library itself creates (one element passed twice, a callable's reference result
// assigned back to its argument, a mutable lambda that keeps a view of one element while the
// library moves or frees it) escapes the call rule. Each model is plain Safe C++ that does what the
// library does, with the callable as a named local (a capturing lambda, which cannot be a named
// local, is inlined: init-captures become locals declared before the loop, by-reference captures
// are the variables themselves, parameters become references bound to the arguments). The oracle
// is the compiler's own checked-code verdict on the model: the library call must get the same one.
type ME = "int" | "std::string" | "Node" | "std::span<Node>" | "std::span<const Node>" | "std::optional<Node>";
const MELEMS: ME[] = ["int", "std::string", "Node", "std::span<Node>", "std::span<const Node>", "std::optional<Node>"];
const mtag = (e: ME) => e.replace(/std::|[<> ]/g, (m) => (m === " " ? "_" : m === "<" ? "(" : m === ">" ? ")" : ""));
type View = { ty: string; of: (p: string) => string; read: (s: string) => string };
const nodeView = (k: (p: string) => string): View => ({ ty: "std::span<const Node>", of: (p) => `std::span<const Node>(${k(p)})`, read: (s) => `${s}[0].x` });
const nodeIter = (k: (p: string) => string): View => ({ ty: "std::vector<Node>::const_iterator", of: (p) => `${k(p)}.cbegin()`, read: (s) => `(*${s}).x` });
// Per element type: an int read (xv), a sub-object of the same type (sub), a write that frees what
// the element owns, a reference kept into what it owns (keep), a view and an iterator of what it
// owns (for a mutable lambda to store), and the range setup: 64 elements (small ranges take sorting
// paths that never pass one element twice), element 0 reads as 0 and the rest as nonzero (so
// erase_if removes the first and moves the rest over it), Node trees sized so assigning a child
// over its parent reallocates.
const MI: Record<ME, { xv: (p: string) => string; sub?: (p: string) => string; write?: (p: string) => string; keep: (p: string) => [string, string]; view?: View; iter?: View; setup: string; fresh?: string }> = {
  int: { xv: (p) => p, write: (p) => `${p} = 5;`, keep: (p) => [`const int& k = ${p};`, "k"], setup: "std::vector<int> r(64); for (size_t i = 0; i < r.size(); i++) r[i] = int(i);", fresh: "1" },
  "std::string": {
    xv: (p) => `(int(${p}[0]) - 'a')`, write: (p) => `${p}.clear(); ${p}.shrink_to_fit();`, keep: (p) => [`const char& k = ${p}[0];`, "int(k)"],
    view: { ty: "std::string_view", of: (p) => `std::string_view(${p})`, read: (s) => `int(${s}[0])` },
    iter: { ty: "std::string::const_iterator", of: (p) => `${p}.cbegin()`, read: (s) => `int(*${s})` },
    setup: "std::vector<std::string> r(64, std::string(100, 'b')); r[0] = std::string(100, 'a');", fresh: "std::string(100, 'c')",
  },
  Node: {
    xv: (p) => `${p}.x`, sub: (p) => `${p}.kids[0]`, write: (p) => `${p}.kids.clear(); ${p}.kids.shrink_to_fit();`, keep: (p) => [`const Node& k = ${p}.kids[0];`, "k.x"],
    view: nodeView((p) => `${p}.kids`), iter: nodeIter((p) => `${p}.kids`),
    setup: "std::vector<Node> r(64); for (size_t i = 0; i < r.size(); i++) { r[i] = mkn(); r[i].x = int(i); }", fresh: "mkn()",
  },
  "std::span<Node>": {
    xv: (p) => `${p}[0].x`, write: (p) => `${p}[0].kids.clear(); ${p}[0].kids.shrink_to_fit();`, keep: (p) => [`const Node& k = ${p}[0].kids[0];`, "k.x"],
    view: nodeView((p) => `${p}[0].kids`), iter: nodeIter((p) => `${p}[0].kids`),
    setup: "std::vector<std::vector<Node>> bases(64); for (size_t i = 0; i < bases.size(); i++) { bases[i].push_back(mkn()); bases[i][0].x = int(i); } std::vector<std::span<Node>> r; for (std::vector<Node>& b : bases) r.push_back(std::span<Node>(b));",
  },
  "std::span<const Node>": {
    xv: (p) => `${p}[0].x`, keep: (p) => [`const Node& k = ${p}[0].kids[0];`, "k.x"],
    view: nodeView((p) => `${p}[0].kids`), iter: nodeIter((p) => `${p}[0].kids`),
    setup: "std::vector<std::vector<Node>> bases(64); for (size_t i = 0; i < bases.size(); i++) { bases[i].push_back(mkn()); bases[i][0].x = int(i); } std::vector<std::span<const Node>> r; for (std::vector<Node>& b : bases) r.push_back(std::span<const Node>(b));",
  },
  "std::optional<Node>": {
    xv: (p) => `(*${p}).x`, write: (p) => `${p}.reset();`, keep: (p) => [`const Node& k = (*${p}).kids[0];`, "k.x"],
    view: nodeView((p) => `(*${p}).kids`), iter: nodeIter((p) => `(*${p}).kids`),
    setup: "std::vector<std::optional<Node>> r(64); for (size_t i = 0; i < r.size(); i++) { r[i] = mkn(); (*r[i]).x = int(i); }", fresh: "std::optional<Node>(mkn())",
  },
};
type MK = "val" | "cref" | "ref" | "auto" | "cauto" | "aref";
const mpty = (ty: string, k: MK) => ({ val: ty, cref: `const ${ty}&`, ref: `${ty}&`, auto: "auto", cauto: "const auto&", aref: "auto&" })[k];
// Can a parameter of this kind write what the element owns? A span<Node> writes through however passed.
const mwritable = (e: ME, k: MK) => (e === "std::span<Node>" ? true : e === "std::span<const Node>" ? false : k === "ref" || k === "aref");

type MCall = {
  id: string;
  form: "lambda" | "fn" | "obj";
  params: [string, string][]; // [type, name]
  ret: string; // "void" for none
  caps?: string; // capture list contents; set means the model inlines the body
  state?: string; // model declarations standing in for init-captures
  body: string;
  retExpr?: string;
};
const mtext = (c: MCall) => {
  const ps = c.params.map(([t, n]) => `${t} ${n}`).join(", ");
  const blk = `{ ${c.body}${c.retExpr ? ` return ${c.retExpr};` : ""} }`;
  if (c.form === "fn") return { pre: `${c.ret} F(${ps}) ${blk}\n`, arg: "F", local: "" };
  if (c.form === "obj") return { pre: `struct Fo { ${c.ret} operator()(${ps}) const ${blk} };\n`, arg: "Fo{}", local: "Fo f;" };
  const lam = `[${c.caps ?? ""}](${ps}) ${c.state ? "mutable " : ""}-> ${c.ret} ${blk}`;
  return { pre: "", arg: lam, local: c.caps === undefined ? `auto f = ${lam};` : (c.state ?? "") };
};
// One call of the callable inside a model: `use` turns the call's value into a statement.
const mcall = (c: MCall, args: string[], use: (v: string) => string) => {
  if (c.caps === undefined) {
    const v = `${c.form === "fn" ? "F" : "f"}(${args.join(", ")})`;
    return c.ret === "void" ? `${v};` : use(v);
  }
  const binds = c.params.map(([t, n], i) => `${t} ${n} = ${args[i]};`).join(" ");
  // A by-value result is a copy made before the caller uses it.
  const v = c.retExpr === undefined ? "" : c.ret.endsWith("&") ? c.retExpr : `${c.ret}(${c.retExpr})`;
  return `{ ${binds} ${c.body}${c.ret === "void" ? "" : ` ${use(v)}`} }`;
};
// Capturing variants for a callable whose element parameter is `p`: read the range, grow the range,
// or keep a view / iterator / vector of views of one element in a mutable lambda and read it on the
// next call (then free what the element owns, if the parameter can write it).
const mcaps = (e: ME, p: string, k: MK) => {
  const I = MI[e];
  const w = mwritable(e, k) && I.write ? ` ${I.write(p)}` : "";
  const out: { id: string; caps: string; state?: string; body: string }[] = [
    { id: "cap-read", caps: "&r, &sum", body: `sum += ${I.xv("r[0]")};` },
    { id: "cap-grow", caps: "&r", body: "r.resize(r.size() + 100);" },
  ];
  if (I.view) {
    const V = I.view;
    out.push({ id: "store-view", caps: `st = ${V.ty}(), &sum`, state: `${V.ty} st{};`, body: `if (st.empty()) st = ${V.of(p)}; else sum += ${V.read("st")};${w}` });
    out.push({ id: "store-vec", caps: `st = std::vector<${V.ty}>(), &sum`, state: `std::vector<${V.ty}> st;`, body: `if (st.empty()) st.push_back(${V.of(p)}); else sum += ${V.read("st[0]")};${w}` });
  }
  if (I.iter) {
    const V = I.iter;
    out.push({ id: "store-iter", caps: `st = ${V.ty}(), first = true, &sum`, state: `${V.ty} st{}; bool first = true;`, body: `if (first) { st = ${V.of(p)}; first = false; } else sum += ${V.read("st")};${w}` });
  }
  return out;
};

type MAlg = { id: string; shape: string; lib: (f: string, e: ME) => string; model: (c: MCall, e: ME) => string; elems?: ME[]; acc?: ME };
const swapIJ = (e: ME) => `${e} t1 = std::move(r[i]); ${e} t2 = std::move(r[j]); r[i] = std::move(t2); r[j] = std::move(t1);`;
// cmp(r[i], r[i]) because the library may compare an element with itself; `moves` swaps between calls.
const cmpModel = (moves: boolean) => (c: MCall, e: ME) =>
  `for (size_t i = 0; i < r.size(); i++) for (size_t j = 0; j < r.size(); j++) { ${mcall(c, ["r[i]", "r[i]"], (v) => `(void)(${v});`)} bool c = false; ${mcall(c, ["r[i]", "r[j]"], (v) => `c = ${v};`)}${moves ? ` if (c) { ${swapIJ(e)} }` : " (void)c;"} }`;
const predModel = (moves: boolean) => (c: MCall, e: ME) =>
  moves
    ? `for (size_t i = 0; i + 1 < r.size(); i++) { ${mcall(c, ["r[i]"], (v) => `(void)(${v});`)} ${e} t = std::move(r[i + 1]); r[i] = std::move(t); }`
    : `for (size_t i = 0; i < r.size(); i++) { ${mcall(c, ["r[i]"], (v) => `(void)(${v});`)} }`;
const foldModel = (c: MCall, e: ME) => `${e} acc = init; for (size_t i = 0; i < r.size(); i++) { ${mcall(c, ["acc", "r[i]"], (v) => `acc = ${v};`)} } (void)acc;`;
const MALGS: MAlg[] = [
  { id: "transform", shape: "map", lib: (f) => `std::transform(r.begin(), r.end(), r.begin(), ${f});`, model: (c) => `for (size_t i = 0; i < r.size(); i++) { ${mcall(c, ["r[i]"], (v) => `r[i] = ${v};`)} }` },
  { id: "transform-out", shape: "map", lib: (f, e) => `std::vector<${e}> out; std::transform(r.begin(), r.end(), std::back_inserter(out), ${f});`, model: (c, e) => `std::vector<${e}> out; for (size_t i = 0; i < r.size(); i++) { ${mcall(c, ["r[i]"], (v) => `out.push_back(${v});`)} }` },
  // Const inputs: passing r twice to the call itself is not what this family measures.
  { id: "ranges::transform2", shape: "map2", lib: (f, e) => `std::vector<${e}> out; std::ranges::transform(std::as_const(r), std::as_const(r), std::back_inserter(out), ${f});`, model: (c, e) => `std::vector<${e}> out; const std::vector<${e}>& cr = r; for (size_t i = 0; i < cr.size(); i++) { ${mcall(c, ["cr[i]", "cr[i]"], (v) => `out.push_back(${v});`)} }` },
  { id: "accumulate", shape: "fold", lib: (f, e) => `${e} res = std::accumulate(r.begin(), r.end(), init, ${f}); (void)res;`, model: foldModel },
  { id: "ranges::fold_left", shape: "fold", lib: (f, e) => `${e} res = std::ranges::fold_left(r, init, ${f}); (void)res;`, model: foldModel },
  { id: "reduce", shape: "fold", lib: (f, e) => `${e} res = std::reduce(r.begin(), r.end(), init, ${f}); (void)res;`, model: foldModel },
  // An accumulator of another type than the elements.
  ...(["accumulate", "ranges::fold_left"] as const).map((a): MAlg => ({
    id: `${a}(Node-over-int)`, shape: "fold", elems: ["int"], acc: "Node",
    lib: (f) => (a === "accumulate" ? `Node res = std::accumulate(r.begin(), r.end(), init, ${f}); (void)res;` : `Node res = std::ranges::fold_left(r, init, ${f}); (void)res;`),
    model: (c) => foldModel(c, "Node"),
  })),
  { id: "for_each", shape: "visit", lib: (f) => `std::for_each(r.begin(), r.end(), ${f});`, model: (c) => `for (size_t i = 0; i < r.size(); i++) { ${mcall(c, ["r[i]"], () => "")} }` },
  { id: "erase_if", shape: "pred", lib: (f) => `std::erase_if(r, ${f});`, model: predModel(true) },
  { id: "remove_if", shape: "pred", lib: (f) => `(void)std::remove_if(r.begin(), r.end(), ${f});`, model: predModel(true) },
  { id: "find_if", shape: "pred", lib: (f) => `(void)std::find_if(r.begin(), r.end(), ${f});`, model: predModel(false) },
  { id: "count_if", shape: "pred", lib: (f) => `(void)std::count_if(r.begin(), r.end(), ${f});`, model: predModel(false) },
  { id: "ranges::any_of", shape: "pred", lib: (f) => `(void)std::ranges::any_of(r, ${f});`, model: predModel(false) },
  { id: "sort", shape: "cmp", lib: (f) => `std::sort(r.begin(), r.end(), ${f});`, model: cmpModel(true) },
  { id: "nth_element", shape: "cmp", lib: (f) => `std::nth_element(r.begin(), r.begin() + 32, r.end(), ${f});`, model: cmpModel(true) },
  { id: "is_sorted", shape: "cmp", lib: (f) => `(void)std::is_sorted(r.begin(), r.end(), ${f});`, model: cmpModel(false) },
  { id: "ranges::equal", shape: "cmp", lib: (f) => `(void)std::ranges::equal(std::as_const(r), std::as_const(r), ${f});`, model: cmpModel(false) },
  { id: "max_element", shape: "cmp", lib: (f) => `(void)std::max_element(r.begin(), r.end(), ${f});`, model: cmpModel(false) },
  { id: "max", shape: "cmp", lib: (f, e) => `const ${e}& m = std::max(r[0], r[0], ${f}); (void)(${MI[e].xv("m")});`, model: (c, e) => `bool c = false; ${mcall(c, ["r[0]", "r[0]"], (v) => `c = ${v};`)} const ${e}& m = c ? r[0] : r[0]; (void)(${MI[e].xv("m")});` },
  { id: "min", shape: "cmp", lib: (f, e) => `const ${e}& m = std::min(r[0], r[1], ${f}); (void)(${MI[e].xv("m")});`, model: (c, e) => `bool c = false; ${mcall(c, ["r[1]", "r[0]"], (v) => `c = ${v};`)} const ${e}& m = c ? r[1] : r[0]; (void)(${MI[e].xv("m")});` },
  { id: "generate", shape: "gen", lib: (f) => `std::generate(r.begin(), r.end(), ${f});`, model: (c) => `for (size_t i = 0; i < r.size(); i++) { ${mcall(c, [], (v) => `r[i] = ${v};`)} }` },
];

// Callables per shape and element type.
function mcallables(shape: string, e: ME, acc: ME): MCall[] {
  const I = MI[e], cs: MCall[] = [];
  const fnOk = (ks: MK[]) => ks.every((k) => k === "val" || k === "cref" || k === "ref");
  // A named function for every plain signature, a function object only for all-const ones (it adds
  // no new parameter shape and each pair costs two compiles).
  const forms = (ks: MK[]): MCall["form"][] => (!fnOk(ks) ? ["lambda"] : ks.every((k) => k === "cref") ? ["lambda", "fn", "obj"] : ["lambda", "fn"]);
  const sig = (ks: MK[], tys: string[]) => ks.map((k, i): [string, string] => [mpty(tys[i], k), "ab"[i]]);
  const kid = (ks: MK[]) => ks.join(",");
  if (shape === "map" || shape === "map2" || shape === "fold") {
    const two = shape !== "map";
    const tys = shape === "fold" ? [acc, e] : [e, e];
    const kss: MK[][] = shape === "map"
      ? [["cref"], ["val"], ["ref"], ["cauto"], ["aref"]]
      : shape === "map2"
        ? [["cref", "cref"], ["val", "val"], ["cauto", "cauto"]]
        : [["cref", "cref"], ["val", "cref"], ["cref", "val"], ["cauto", "cauto"]];
    // Results: a copy, a reference to a parameter, a reference to a parameter's child (Node only).
    const rt = tys[0] as ME;
    const rets: [string, string, string][] = [["val", rt, "a"], ["ref", `const ${rt}&`, "a"]];
    if (MI[rt].sub) rets.push(["val-sub", rt, MI[rt].sub!("a")], ["ref-sub", `const ${rt}&`, MI[rt].sub!("a")]);
    if (shape === "fold" && acc === e) rets.push(["ref-b", `const ${e}&`, "b"]);
    if (shape === "fold" && acc === e && I.sub) rets.push(["ref-sub-b", `const ${e}&`, I.sub("b")]);
    for (const ks of kss)
      for (const [rid, ret, rx] of rets)
        for (const form of forms(ks)) {
          cs.push({ id: `${form}(${kid(ks)})->${rid}`, form, params: sig(ks, tys), ret, body: "", retExpr: rx });
        }
    // Capturing lambdas: a copy of the element parameter is the result.
    const pk: MK[] = two ? ["cref", "cref"] : ["cref"];
    const ep = shape === "fold" ? "b" : "a";
    for (const k of ["cref", "ref"] as MK[]) {
      if (shape !== "map" && k === "ref") continue;
      for (const cp of mcaps(e, ep, k)) {
        const ks = shape === "map" ? [k] : pk;
        cs.push({ id: `lambda(${kid(ks)})/${cp.id}`, form: "lambda", params: sig(ks, tys), ret: rt, caps: cp.caps, state: cp.state, body: cp.body, retExpr: "a" });
      }
    }
  } else if (shape === "visit" || shape === "pred") {
    const ret = shape === "visit" ? "void" : "bool";
    const rx = shape === "visit" ? undefined : `${I.xv("a")} == 0`;
    for (const k of ["cref", "val", "ref", "cauto", "aref"] as MK[]) {
      const w = mwritable(e, k) && I.write ? I.write("a") : "";
      for (const form of forms([k])) cs.push({ id: `${form}(${k})`, form, params: sig([k], [e]), ret, body: w || (rx ? "" : `(void)(${I.xv("a")});`), retExpr: rx });
      if (k === "cauto" || k === "aref") continue;
      for (const cp of mcaps(e, "a", k))
        cs.push({ id: `lambda(${k})/${cp.id}`, form: "lambda", params: sig([k], [e]), ret, caps: cp.caps, state: cp.state, body: cp.body, retExpr: rx });
    }
  } else if (shape === "cmp") {
    const kss: MK[][] = [["cref", "cref"], ["val", "val"], ["ref", "ref"], ["ref", "cref"], ["cauto", "cauto"], ["aref", "aref"], ["auto", "auto"]];
    for (const ks of kss) {
      // A writable first parameter: keep a reference into the second, free what the first owns, read.
      let body = "", rx = `${I.xv("a")} < ${I.xv("b")}`;
      if (mwritable(e, ks[0]) && I.write) {
        const [kd, kr] = I.keep("b");
        body = `${kd} ${I.write("a")}`;
        rx = `${kr} < 0`;
      }
      for (const form of forms(ks)) cs.push({ id: `${form}(${kid(ks)})`, form, params: sig(ks, [e, e]), ret: "bool", body, retExpr: rx });
    }
    for (const cp of mcaps(e, "a", "cref")) {
      if (cp.id === "cap-grow") continue;
      cs.push({ id: `lambda(cref,cref)/${cp.id}`, form: "lambda", params: sig(["cref", "cref"], [e, e]), ret: "bool", caps: cp.caps, state: cp.state, body: cp.body, retExpr: `${I.xv("a")} < ${I.xv("b")}` });
    }
  } else if (shape === "gen") {
    const g = (id: string, ret: string, rx: string, caps?: string, state?: string, form: MCall["form"] = "lambda") => cs.push({ id, form, params: [], ret, caps, state, body: "", retExpr: rx });
    if (I.fresh) {
      g("lambda->val", e, I.fresh);
      g("fn->val", e, I.fresh, undefined, undefined, "fn");
    }
    g("lambda(&r)->val", e, "r[0]", "&r");
    g("lambda(&r)->ref", `const ${e}&`, "r[0]", "&r");
    if (I.sub) {
      g("lambda(&r)->val-sub", e, I.sub("r[0]"), "&r");
      g("lambda(&r)->ref-sub", `const ${e}&`, I.sub("r[0]"), "&r");
    }
    if (e === "int") g("lambda(n=0)mutable->val", "int", "n++", "n = 0", "int n = 0;");
  }
  return cs;
}

const MINCLUDES = ["algorithm", "iterator", "numeric", "optional", "span", "string", "string_view", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
const MHEADER = `${MINCLUDES}struct Node { std::vector<Node> kids; int x = 0; };
// One child with four grandchildren: assigning the child over its parent reallocates the parent's
// children while the child is read.
inline Node mkn() { Node n; n.kids.resize(1); n.kids[0].kids.resize(4); return n; }
`;
type MPair = { id: string; alg: string; lib: string; model: string };
const mpairs: MPair[] = [];
for (const alg of MALGS)
  for (const e of alg.elems ?? MELEMS) {
    const acc = alg.acc ?? e;
    for (const c of mcallables(alg.shape, e, acc)) {
      const t = mtext(c);
      const init = alg.shape === "fold" ? `  ${acc} init = ${acc === e ? "r[0]" : "mkn()"};\n` : "";
      const head = `${MHEADER}${t.pre}void test() {\n  ${MI[e].setup}\n  int sum = 0;\n${init}`;
      const tail = `\n  (void)sum;\n}\n${MAIN}`;
      mpairs.push({
        id: `model/${alg.id}/${c.id}/${mtag(e)}`,
        alg: alg.id,
        lib: `${head}  ${alg.lib(t.arg, e)}${tail}`,
        model: `${head}  ${t.local}\n  ${alg.model(c, e)}${tail}`,
      });
    }
  }

// --- Family 7: every library path that stores a view into a carrier that may hold several. -------
// std::vector, deque, array and optional may hold views; inside one value multiOk applies. The store
// paths are not a hand-written list: they are the public members of each carrier as libc++ declares
// them (read from an AST dump of the headers this compiler uses) whose parameters can carry an
// element, the members returning a writable element reference (used as an assignment target), and a
// fixed list of free functions that swap or write through iterators. Each program makes the carrier
// hold a view X of r and stores a view Y through one path; the oracle judges what the carrier holds
// afterwards (Y over r[0].children, over r again, or over another vector).
type CKind = "seq" | "array" | "optional";
const CARRIERS: { id: string; kind: CKind; ty: string }[] = [
  { id: "vector", kind: "seq", ty: "std::vector<V>" },
  { id: "deque", kind: "seq", ty: "std::deque<V>" },
  { id: "array", kind: "array", ty: "std::array<V, 2>" },
  { id: "optional", kind: "optional", ty: "std::optional<V>" },
];
const CINCLUDES = ["algorithm", "array", "deque", "iterator", "memory", "optional", "ranges", "span", "string", "string_view", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
const CHEADER = `${CINCLUDES}struct Node { std::vector<Node> children; int value = 42; };
// Three levels, so freeing r[0].children frees what a view of r[0].children[0].children points to.
inline std::vector<Node> mk() {
  std::vector<Node> r(2);
  for (Node& n : r) { n.children.resize(2); for (Node& c : n.children) c.children.resize(2); }
  return r;
}
`;

// Parameter kinds, from the declared type as libc++ spells it (template parameter names included).
function pkind(t: string, carrier: string): string {
  t = t.replace(/\s+/g, " ").trim();
  if (/^(const value_type &|const_reference|const _Tp &)$/.test(t)) return "cv";
  if (/^(value_type &&|_Tp &&)$/.test(t)) return "rv";
  if (t === "_Args &&...") return "args";
  if (t === "initializer_list<value_type>") return "il";
  if (t === "initializer_list<_Up>") return "ilu";
  if (/^_Input\w*$/.test(t)) return "iti";
  if (/^_(Forward|RA|Bi|RandomAccess)\w*$/.test(t)) return "itf";
  if (t === "from_range_t") return "fr";
  if (t === "_Range &&") return "rng";
  if (t === "size_type") return "n";
  if (t === "const_iterator") return "pos";
  if (/allocator|^const _Allocator &$/.test(t)) return "alloc";
  const self = new RegExp(`^(const )?${carrier}<_Tp[^>]*> (&&|&)$`).exec(t);
  if (self) return self[1] ? "selfc" : self[2] === "&&" ? "selfr" : "selfl";
  if (t === "const optional<_Up> &") return "optu";
  if (t === "optional<_Up> &&") return "optur";
  if (t === "_Up &&") return "up";
  if (t === "_InPlaceT" || t === "in_place_t") return "inplace";
  if (t === "nullopt_t") return "nullopt";
  if (t === "_Func &&") return "func";
  return `?${t}`;
}
// Kinds through which an element value can arrive.
const VALUE_KINDS = new Set(["cv", "rv", "args", "il", "ilu", "iti", "itf", "rng", "selfc", "selfr", "selfl", "optu", "optur", "up"]);
// Members returning a writable element (or an iterator or pointer to one), used as `target = Y`.
const TARGETS: Record<string, { expr: (rq: string) => string; idx: 0 | 1 }> = {
  "operator[]": { expr: () => "c[1]", idx: 1 },
  at: { expr: () => "c.at(1)", idx: 1 },
  front: { expr: () => "c.front()", idx: 0 },
  back: { expr: () => "c.back()", idx: 1 },
  begin: { expr: () => "*c.begin()", idx: 0 },
  end: { expr: () => "*(c.end() - 1)", idx: 1 },
  rbegin: { expr: () => "*c.rbegin()", idx: 1 },
  rend: { expr: () => "*(c.rend() - 1)", idx: 0 },
  data: { expr: () => "c.data()[1]", idx: 1 },
  value: { expr: (rq) => (rq === "&&" ? "std::move(c).value()" : "c.value()"), idx: 0 },
  "operator*": { expr: (rq) => (rq === "&&" ? "*std::move(c)" : "*c"), idx: 0 },
  "operator->": { expr: () => "*c.operator->()", idx: 0 },
};
// Non-const members taking a value that never store it into the carrier.
const NO_STORE: Record<string, string> = { value_or: "returns a copy", and_then: "returns a new value", transform: "returns a new value", or_else: "returns a new value" };

type Ovl = { name: string; sig: string; kinds: string[]; ctor: boolean; isConst: boolean; refq: string; ret: string };
async function enumerateCarrier(car: string): Promise<Ovl[]> {
  const tu = join(OUT, "carrier-enum.cpp");
  writeFileSync(tu, CINCLUDES);
  const r = await run([CXX, "-std=c++23", ...sysroot, "-fsyntax-only", "-Xclang", "-ast-dump=json", "-Xclang", `-ast-dump-filter=std::${car}`, tu]);
  if (r.code !== 0) throw new Error(`AST dump of std::${car} failed:\n${r.err}`);
  // The filter prints one JSON object per matching declaration, back to back.
  const objs = r.out.split(/\n}\n(?={)/).map((s, i, a) => JSON.parse(i < a.length - 1 ? s + "\n}" : s));
  const out: Ovl[] = [];
  for (const o of objs) {
    if (o.kind !== "ClassTemplateDecl" || o.name !== car) continue;
    const def = o.inner?.find((x: any) => x.kind === "CXXRecordDecl" && x.completeDefinition);
    if (!def) continue;
    let access = def.tagUsed === "class" ? "private" : "public";
    for (const m of def.inner ?? []) {
      if (m.kind === "AccessSpecDecl") { access = m.access; continue; }
      if (access !== "public") continue;
      const f = m.kind === "FunctionTemplateDecl" ? m.inner?.find((x: any) => /^CXX(Method|Constructor)Decl$/.test(x.kind)) : m;
      if (!f || !/^CXX(Method|Constructor)Decl$/.test(f.kind) || f.isImplicit || f.explicitlyDeleted) continue;
      const qt: string = f.type.qualType;
      const params: string[] = (f.inner ?? []).filter((x: any) => x.kind === "ParmVarDecl").map((x: any) => x.type.qualType);
      const tail = qt.slice(qt.lastIndexOf(")") + 1);
      out.push({
        name: f.kind === "CXXConstructorDecl" ? "ctor" : f.name,
        sig: `${f.kind === "CXXConstructorDecl" ? car : f.name}${qt.slice(qt.indexOf("("))}`,
        kinds: params.map((p) => pkind(p, car)),
        ctor: f.kind === "CXXConstructorDecl",
        isConst: /^\s*const\b/.test(tail),
        refq: /&&/.test(tail) ? "&&" : "",
        ret: qt.slice(0, qt.indexOf("(")).trim(),
      });
    }
  }
  return out;
}

// One store path: statements with @X @Y @YR (Y's source itself) @Z @W, and what the carrier holds after.
type Lbl = "X" | "Y" | "Z" | "W" | "Q";
type CPath = { id: string; sigs: string[]; pre: string; stmt: string; post: string; final: Lbl[]; uses: string[] };
const PRE1: Record<CKind, string> = { seq: "C c; c.push_back(@X);", array: "", optional: "" };
const preTwo = (k: CKind, idx: 0 | 1) => {
  const [a, b] = idx === 0 ? ["@Z", "@X"] : ["@X", "@Z"];
  return k === "seq" ? `C c; c.push_back(${a}); c.push_back(${b});` : k === "array" ? `C c{${a}, ${b}};` : "C c{@Z};";
};
const PRE_REPLACE: Record<CKind, string> = { seq: "C c;", array: "C c{@Z, @W};", optional: "C c{@Z};" };
const DC: Record<CKind, string> = { seq: "C dc; dc.push_back(@Y);", array: "C dc{@Y, @Q};", optional: "C dc{@Y};" };
const DC_FINAL: Record<CKind, Lbl[]> = { seq: ["Y"], array: ["Y", "Q"], optional: ["Y"] };
// After a path that replaces everything the carrier holds, X goes back in by a path the value family
// covers: what remains is the replacement's content next to X.
const replaced = (k: CKind, p: Lbl[]): { post: string; final: Lbl[] } =>
  k === "seq" ? { post: "c.push_back(@X);", final: [...p, "X"] } : k === "array" ? { post: "c[1] = @X;", final: [p[0], "X"] } : { post: "", final: p };
const usesOf = (s: string) => ["yv", "src", "inp", "dc", "du"].filter((n) => new RegExp(`\\b${n}\\b`).test(s));

function storePaths(car: (typeof CARRIERS)[number], o: Ovl): CPath[] {
  const k = car.kind;
  const raws = o.kinds.some((x) => x === "args" || x === "up") ? [false, true] : [false];
  return raws.map((raw) => {
    const args: string[] = [];
    for (let i = 0; i < o.kinds.length; i++) {
      const x = o.kinds[i];
      if (x === "cv") args.push("yv");
      else if (x === "rv") args.push("@Y");
      else if (x === "args" || x === "up") args.push(raw ? "@YR" : "@Y");
      else if (x === "il" || x === "ilu") args.push("{@Y}");
      else if (x === "itf" || x === "iti") { args.push(x === "itf" ? "src.begin(), src.end()" : "inp.begin(), inp.end()"); i++; }
      else if (x === "fr") args.push("std::from_range");
      else if (x === "rng") args.push("src");
      else if (x === "n") args.push(o.name === "resize" ? "2" : "1");
      else if (x === "pos") args.push("c.end()");
      else if (x === "alloc") args.push("std::allocator<V>()");
      else if (x === "selfc" || x === "selfl") args.push("dc");
      else if (x === "selfr") args.push("std::move(dc)");
      else if (x === "optu") args.push("du");
      else if (x === "optur") args.push("std::move(du)");
      else if (x === "inplace") args.push("std::in_place");
    }
    const payload: Lbl[] = o.kinds.some((x) => /^self/.test(x)) ? DC_FINAL[k] : ["Y"];
    let pre = "", post = "", final: Lbl[];
    let stmt = o.ctor ? `C c(${args.join(", ")});` : o.name === "operator=" ? `c = ${args[0]};` : `c.${o.name}(${args.join(", ")});`;
    if (o.ctor || k === "optional" || ["operator=", "assign", "assign_range", "swap"].includes(o.name)) {
      if (!o.ctor) pre = PRE_REPLACE[k];
      ({ post, final } = replaced(k, payload));
    } else if (o.name === "fill") {
      pre = PRE_REPLACE[k];
      final = ["Y", "Y"];
    } else if (["push_front", "emplace_front", "prepend_range"].includes(o.name)) {
      pre = PRE1[k];
      final = [...payload, "X"];
    } else {
      pre = PRE1[k];
      final = ["X", ...payload];
    }
    const id = `${o.name}(${o.kinds.join(",")})${raw ? "[raw]" : ""}`;
    return { id, sigs: [o.sig], pre, stmt, post, final, uses: usesOf(stmt) };
  });
}
function targetPath(car: (typeof CARRIERS)[number], o: Ovl): CPath {
  const t = TARGETS[o.name];
  const idx = car.kind === "optional" ? 0 : t.idx;
  const final: Lbl[] = car.kind === "optional" ? ["Y"] : idx === 0 ? ["Y", "X"] : ["X", "Y"];
  return { id: `${o.name}${o.refq}=`, sigs: [o.sig], pre: preTwo(car.kind, idx), stmt: `${t.expr(o.refq)} = @Y;`, post: "", final, uses: [] };
}
// Members the AST of the class template does not show (array's are implicit), and free functions.
// `on` limits a path to carriers where it can apply; plain C++ rejecting it elsewhere is INVALID anyway.
type Free = { id: string; on: CKind[]; mode: "replace" | "elem" | "one" | "front" | "fillall" | "aggregate"; stmt: string };
const ALL: CKind[] = ["seq", "array", "optional"], ITER: CKind[] = ["seq", "array"], SEQ: CKind[] = ["seq"];
const FREE: Free[] = [
  { id: "implicit:copy-ctor", on: ["array"], mode: "replace", stmt: "C c(dc);" },
  { id: "implicit:move-ctor", on: ["array"], mode: "replace", stmt: "C c(std::move(dc));" },
  { id: "implicit:copy-assign", on: ["array"], mode: "replace", stmt: "c = dc;" },
  { id: "implicit:move-assign", on: ["array"], mode: "replace", stmt: "c = std::move(dc);" },
  { id: "aggregate", on: ["array"], mode: "aggregate", stmt: "C c{@Y, @X};" },
  { id: "std::swap(c,d)", on: ALL, mode: "replace", stmt: "std::swap(c, dc);" },
  { id: "std::ranges::swap(c,d)", on: ALL, mode: "replace", stmt: "std::ranges::swap(c, dc);" },
  { id: "std::exchange(c,d)", on: ALL, mode: "replace", stmt: "(void)std::exchange(c, dc);" },
  { id: "std::exchange(c,move(d))", on: ALL, mode: "replace", stmt: "(void)std::exchange(c, std::move(dc));" },
  { id: "std::swap(elem,y)", on: ALL, mode: "elem", stmt: "std::swap(ELEM, yv);" },
  { id: "std::ranges::swap(elem,y)", on: ALL, mode: "elem", stmt: "std::ranges::swap(ELEM, yv);" },
  { id: "std::exchange(elem,Y)", on: ALL, mode: "elem", stmt: "(void)std::exchange(ELEM, @Y);" },
  { id: "std::iter_swap", on: ITER, mode: "elem", stmt: "std::iter_swap(c.begin() + 1, src.begin());" },
  { id: "std::ranges::iter_swap", on: ITER, mode: "elem", stmt: "std::ranges::iter_swap(c.begin() + 1, src.begin());" },
  { id: "std::swap_ranges", on: ITER, mode: "elem", stmt: "std::swap_ranges(c.begin() + 1, c.end(), src.begin());" },
  { id: "std::fill", on: ITER, mode: "elem", stmt: "std::fill(c.begin() + 1, c.end(), @Y);" },
  { id: "std::fill_n", on: ITER, mode: "elem", stmt: "std::fill_n(c.begin() + 1, 1, @Y);" },
  { id: "std::ranges::fill", on: ITER, mode: "elem", stmt: "std::ranges::fill(c.begin() + 1, c.end(), @Y);" },
  { id: "std::ranges::fill_n", on: ITER, mode: "elem", stmt: "std::ranges::fill_n(c.begin() + 1, 1, @Y);" },
  { id: "std::copy", on: ITER, mode: "elem", stmt: "std::copy(src.begin(), src.end(), c.begin() + 1);" },
  { id: "std::copy_n", on: ITER, mode: "elem", stmt: "std::copy_n(src.begin(), 1, c.begin() + 1);" },
  { id: "std::copy_backward", on: ITER, mode: "elem", stmt: "std::copy_backward(src.begin(), src.end(), c.end());" },
  { id: "std::move", on: ITER, mode: "elem", stmt: "std::move(src.begin(), src.end(), c.begin() + 1);" },
  { id: "std::move_backward", on: ITER, mode: "elem", stmt: "std::move_backward(src.begin(), src.end(), c.end());" },
  { id: "std::ranges::copy", on: ITER, mode: "elem", stmt: "std::ranges::copy(src, c.begin() + 1);" },
  { id: "std::ranges::copy_n", on: ITER, mode: "elem", stmt: "std::ranges::copy_n(src.begin(), 1, c.begin() + 1);" },
  { id: "std::ranges::copy_backward", on: ITER, mode: "elem", stmt: "std::ranges::copy_backward(src, c.end());" },
  { id: "std::ranges::move", on: ITER, mode: "elem", stmt: "std::ranges::move(src, c.begin() + 1);" },
  { id: "std::ranges::move_backward", on: ITER, mode: "elem", stmt: "std::ranges::move_backward(src, c.end());" },
  { id: "std::uninitialized_copy", on: ITER, mode: "elem", stmt: "std::uninitialized_copy(src.begin(), src.end(), c.begin() + 1);" },
  { id: "std::uninitialized_copy_n", on: ITER, mode: "elem", stmt: "std::uninitialized_copy_n(src.begin(), 1, c.begin() + 1);" },
  { id: "std::uninitialized_move", on: ITER, mode: "elem", stmt: "std::uninitialized_move(src.begin(), src.end(), c.begin() + 1);" },
  { id: "std::uninitialized_fill", on: ITER, mode: "elem", stmt: "std::uninitialized_fill(c.begin() + 1, c.end(), @Y);" },
  { id: "std::uninitialized_fill_n", on: ITER, mode: "elem", stmt: "std::uninitialized_fill_n(c.begin() + 1, 1, @Y);" },
  { id: "std::ranges::uninitialized_copy", on: ITER, mode: "elem", stmt: "std::ranges::uninitialized_copy(src.begin(), src.end(), c.begin() + 1, c.end());" },
  { id: "std::ranges::uninitialized_fill", on: ITER, mode: "elem", stmt: "std::ranges::uninitialized_fill(c.begin() + 1, c.end(), @Y);" },
  { id: "std::replace_if", on: ITER, mode: "elem", stmt: "std::replace_if(c.begin() + 1, c.end(), [](const V&) { return true; }, @Y);" },
  { id: "std::transform", on: ITER, mode: "elem", stmt: "std::transform(src.begin(), src.end(), c.begin() + 1, [](V v) { return v; });" },
  { id: "std::ranges::transform", on: ITER, mode: "elem", stmt: "std::ranges::transform(src, c.begin() + 1, [](V v) { return v; });" },
  { id: "std::copy->back_inserter", on: SEQ, mode: "one", stmt: "std::copy(src.begin(), src.end(), std::back_inserter(c));" },
  { id: "std::ranges::copy->back_inserter", on: SEQ, mode: "one", stmt: "std::ranges::copy(src, std::back_inserter(c));" },
  { id: "std::fill_n->back_inserter", on: SEQ, mode: "one", stmt: "std::fill_n(std::back_inserter(c), 1, @Y);" },
  { id: "*back_inserter=", on: SEQ, mode: "one", stmt: "*std::back_inserter(c) = @Y;" },
  { id: "std::copy->inserter", on: SEQ, mode: "one", stmt: "std::copy(src.begin(), src.end(), std::inserter(c, c.end()));" },
  { id: "std::copy->front_inserter", on: SEQ, mode: "front", stmt: "std::copy(src.begin(), src.end(), std::front_inserter(c));" },
  { id: "std::fill(all)", on: ITER, mode: "fillall", stmt: "std::fill(c.begin(), c.end(), @Y);" },
  { id: "std::ranges::fill(all)", on: ITER, mode: "fillall", stmt: "std::ranges::fill(c, @Y);" },
];
function freePath(k: CKind, f: Free): CPath {
  const stmt = f.stmt.replace("ELEM", k === "optional" ? "*c" : "c[1]");
  const p = { id: f.id, sigs: [f.id], stmt, uses: usesOf(stmt), pre: "", post: "", final: [] as Lbl[] };
  if (f.mode === "replace") return { ...p, pre: f.stmt.startsWith("C c") ? "" : PRE_REPLACE[k], ...replaced(k, DC_FINAL[k]) };
  if (f.mode === "aggregate") return { ...p, final: ["Y", "X"] };
  if (f.mode === "elem") return { ...p, pre: preTwo(k, 1), final: k === "optional" ? ["Y"] : ["X", "Y"] };
  if (f.mode === "fillall") return { ...p, pre: preTwo(k, 1), final: ["Y", "Y"] };
  return { ...p, pre: PRE1[k], final: f.mode === "front" ? ["Y", "X"] : ["X", "Y"] };
}

// Element types and the three placements of Y. Loans: X over r, Z and W over their own vectors,
// Y over r[0].children (child), r (same) or another vector (disjoint).
type CV = { id: string; ty: string; mut: boolean; setup: string; x: string; z: string; w: string; q: string; y: Record<string, [string, string]>; du: (raw: string) => string };
const span = (e: string): Omit<CV, "id" | "mut" | "du"> => ({
  ty: `std::span<${e}>`,
  setup: "std::vector<Node> r = mk(); std::vector<Node> other = mk(); std::vector<Node> z = mk(); std::vector<Node> w = mk(); std::vector<Node> q = mk();",
  x: "V(r)", z: "V(z)", w: "V(w)", q: "V(q)",
  y: { child: ["V(r[0].children)", "r[0].children"], same: ["V(r)", "r"], disjoint: ["V(other)", "other"] },
});
const CVS: CV[] = [
  { id: "span(Node)", mut: true, ...span("Node"), du: (s) => `std::optional<std::span<Node, 1>> du{std::span<Node>(${s}).first<1>()};` },
  { id: "span(const_Node)", mut: false, ...span("const Node"), du: (s) => `std::optional<std::span<Node>> du{std::span<Node>(${s})};` },
  {
    id: "string_view", ty: "std::string_view", mut: false,
    setup: "std::string rs(32, 'a'), os(32, 'b'), zs(32, 'c'), ws(32, 'd'), qs(32, 'e');",
    x: "V(rs)", z: "V(zs)", w: "V(ws)", q: "V(qs)",
    y: { child: ["V(rs).substr(1)", "rs"], same: ["V(rs)", "rs"], disjoint: ["V(os)", "os"] },
    du: (s) => `std::optional<std::string_view> du{V(${s})};`,
  },
];
const LOAN: Record<string, string> = { child: "rc", same: "r", disjoint: "o" };
const cov = (p: string, q: string) => p === q || (p[0] === "r" && q[0] === "r");

type CMeta = { carrier: string; path: string; sit: string; vty: string; where?: number };
const cmeta = new Map<string, CMeta>();
const cpathCounts: Record<string, { members: number; stores: number; targets: number; free: number; skipped: number }> = {};
async function buildCarrierFamily() {
  const listing: string[] = [];
  for (const car of CARRIERS) {
    const ovls = await enumerateCarrier(car.id);
    const paths: CPath[] = [];
    let skipped = 0, stores = 0, targets = 0;
    for (const o of ovls) {
      const unknown = o.kinds.filter((x) => x.startsWith("?"));
      const line = `${car.id}\t${o.sig}`;
      if (o.isConst) continue;
      // libc++ internals that happen to be public (reserved names) are not part of the interface.
      if (o.name.startsWith("__")) { listing.push(`${line}\tinternal (reserved name)`); skipped++; continue; }
      if (NO_STORE[o.name]) { listing.push(`${line}\tnot a store: ${NO_STORE[o.name]}`); skipped++; continue; }
      if (o.kinds.some((x) => VALUE_KINDS.has(x))) {
        if (unknown.length) { listing.push(`${line}\tSKIPPED: unknown parameter ${unknown.join(", ")}`); skipped++; continue; }
        for (const p of storePaths(car, o)) { paths.push(p); listing.push(`${line}\tstore\t${p.id}`); }
        stores++;
      } else if (TARGETS[o.name] && o.kinds.length <= 1) {
        const p = targetPath(car, o);
        paths.push(p); listing.push(`${line}\ttarget\t${p.id}`); targets++;
      } else if (unknown.length) {
        listing.push(`${line}\tSKIPPED: unknown parameter ${unknown.join(", ")}`); skipped++;
      }
    }
    // Fail closed: a parser that matches nothing must not pass as "no false accepts".
    if (!stores || !targets) throw new Error(`carrier family: found ${stores} store and ${targets} target members of std::${car.id}; the AST parser no longer matches libc++`);
    const frees = FREE.filter((f) => f.on.includes(car.kind)).map((f) => freePath(car.kind, f));
    for (const p of frees) listing.push(`${car.id}\t${p.id}\tfree\t${p.id}`);
    // Overloads that give the same program are one path.
    const byStmt = new Map<string, CPath>();
    for (const p of [...paths, ...frees]) {
      const key = p.pre + p.stmt + p.post;
      const q = byStmt.get(key);
      if (q) q.sigs.push(...p.sigs);
      else byStmt.set(key, p);
    }
    cpathCounts[car.id] = { members: stores + targets, stores, targets, free: frees.length, skipped };
    for (const p of byStmt.values()) for (const v of CVS) for (const sit of Object.keys(v.y)) addCarrierProg(car, p, v, sit);
  }
  writeFileSync(join(OUT, "carrier-paths.txt"), listing.join("\n") + "\n");
}
function addCarrierProg(car: (typeof CARRIERS)[number], p: CPath, v: CV, sit: string) {
  const [y, yr] = v.y[sit];
  const sub = (s: string) => s.replace(/@YR/g, yr).replace(/@Y/g, y).replace(/@X/g, v.x).replace(/@Z/g, v.z).replace(/@W/g, v.w).replace(/@Q/g, v.q);
  const loan = (l: Lbl) => (l === "Y" ? LOAN[sit] : l === "X" ? "r" : l.toLowerCase());
  const els = p.final.map((l) => ({ mut: v.mut, owns: true, loans: [loan(l)] }));
  const ok = multiOk(els, cov);
  const decls: string[] = [];
  if (p.uses.includes("yv")) decls.push("V yv = @Y;");
  if (p.uses.includes("src") || p.uses.includes("inp")) decls.push("std::array<V, 1> src{@Y};");
  if (p.uses.includes("inp")) decls.push("auto inp = src | std::views::transform([](V e) { return e; });"); // input iterators
  if (p.uses.includes("dc")) decls.push(DC[car.kind]);
  if (p.uses.includes("du")) decls.push(v.du(yr));
  // ASan use: keep a reference through one of an overlapping pair (the child view if there is one),
  // free through the other, read what was kept.
  let use = "";
  if (!ok && car.kind !== "optional") {
    let pi = -1, pj = -1;
    for (let i = 0; i < els.length && pi < 0; i++) for (let j = i + 1; j < els.length; j++) if (cov(els[i].loans[0], els[j].loans[0])) { pi = i; pj = j; break; }
    const [keep, wr] = els[pi].loans[0] === "rc" ? [pi, pj] : [pj, pi];
    use = `  { const Node& k = c[${keep}][0].children[0]; c[${wr}][0].children = std::vector<Node>(100); sink = sink + k.value; }\n`;
  }
  const head = `${CHEADER}#ifdef BODY\nstatic volatile int sink;\n#endif\nvoid test() {\n  ${v.setup}\n  using V = ${v.ty};\n  using C = ${car.ty};\n` +
    decls.map((d) => `  ${sub(d)}\n`).join("") + (p.pre ? `  ${sub(p.pre)}\n` : "");
  const src = `${head}  ${sub(p.stmt)}\n` + (p.post ? `  ${sub(p.post)}\n` : "") + `#ifdef BODY\n${use}#endif\n}\n${MAIN}`;
  // Operator names in words, so no two paths share a file name.
  const pid = p.id.replace(/operator\[\]/g, "subscript").replace(/operator\*/g, "deref").replace(/operator->/g, "arrow").replace(/operator=/g, "assign-op")
    .replace(/^\*back_inserter=$/, "back_inserter-target").replace(/&&=$/, "-rvalue-target").replace(/=$/, "-target");
  const id = `carrier/${car.id}/${pid}/${v.id}/${sit}`;
  progs.push({ id, family: "carrier", src, expect: ok ? "accept" : "refuse", why: ok ? "multiOk" : "multiOk: two views in the carrier overlap, one writable" });
  cmeta.set(id, { carrier: car.id, path: p.id, sit, vty: v.id, where: head.split("\n").length });
}

// --- Family 8: a borrow into an input element held across every library algorithm. ------------
// Oracle: the standard's effect on the input ranges. An algorithm that modifies its inputs or moves
// from them ([alg.modifying.operations], [alg.sorting] permutations, [specialized.algorithms]
// uninitialized_move) may replace or free an element's buffer (a moved-from std::string may keep or
// free it: counted as freed), so a borrow into an element that is used after the call must be
// refused. One that only reads its inputs (and writes through an output iterator or output range
// that is another vector) leaves the borrow valid. The names come from libc++'s own headers, so a
// new algorithm without a row here fails the run instead of going untested.
type AlgEff = "reads" | "writes";
// std: call with iterators; rg: the std::ranges form. `second` is the effect on w when the call
// names it as a second input (default reads).
type AlgRow = { std?: string; rg?: string; eff: AlgEff; second?: AlgEff };
const A_PRED = "[](const std::string& s) { return s.empty(); }";
const A_WRITE = "[](std::string& s) { s = std::string(200, 'y'); }";
const A_GEN = "[] { return std::string(200, 'y'); }";
const A_ID = "[](const std::string& s) { return s; }";
const A_CAT = "[](const std::string& a, const std::string& b) { return a + b; }";
const ALGO_ROWS: Record<string, AlgRow> = {
  // Read their inputs.
  adjacent_find: { eff: "reads", std: "std::adjacent_find(v.begin(), v.end())", rg: "std::ranges::adjacent_find(v)" },
  all_of: { eff: "reads", std: `std::all_of(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::all_of(v, ${A_PRED})` },
  any_of: { eff: "reads", std: `std::any_of(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::any_of(v, ${A_PRED})` },
  none_of: { eff: "reads", std: `std::none_of(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::none_of(v, ${A_PRED})` },
  binary_search: { eff: "reads", std: "std::binary_search(v.begin(), v.end(), s0)", rg: "std::ranges::binary_search(v, s0)" },
  clamp: { eff: "reads", std: "std::clamp(v[0], w[0], w[1])", rg: "std::ranges::clamp(v[0], w[0], w[1])" },
  contains: { eff: "reads", rg: "std::ranges::contains(v, s0)" },
  contains_subrange: { eff: "reads", rg: "std::ranges::contains_subrange(v, w)" },
  copy: { eff: "reads", std: "std::copy(v.begin(), v.end(), std::back_inserter(out))", rg: "std::ranges::copy(v, std::back_inserter(out))" },
  copy_backward: { eff: "reads", std: "std::copy_backward(v.begin(), v.end(), out.end())", rg: "std::ranges::copy_backward(v, out.end())" },
  copy_if: { eff: "reads", std: `std::copy_if(v.begin(), v.end(), std::back_inserter(out), ${A_PRED})`, rg: `std::ranges::copy_if(v, std::back_inserter(out), ${A_PRED})` },
  copy_n: { eff: "reads", std: "std::copy_n(v.begin(), 2, std::back_inserter(out))", rg: "std::ranges::copy_n(v.begin(), 2, std::back_inserter(out))" },
  count: { eff: "reads", std: "std::count(v.begin(), v.end(), s0)", rg: "std::ranges::count(v, s0)" },
  count_if: { eff: "reads", std: `std::count_if(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::count_if(v, ${A_PRED})` },
  ends_with: { eff: "reads", rg: "std::ranges::ends_with(v, w)" },
  equal: { eff: "reads", std: "std::equal(v.begin(), v.end(), w.begin())", rg: "std::ranges::equal(v, w)" },
  equal_range: { eff: "reads", std: "std::equal_range(v.begin(), v.end(), s0)", rg: "std::ranges::equal_range(v, s0)" },
  find: { eff: "reads", std: "std::find(v.begin(), v.end(), s0)", rg: "std::ranges::find(v, s0)" },
  find_end: { eff: "reads", std: "std::find_end(v.begin(), v.end(), w.begin(), w.end())", rg: "std::ranges::find_end(v, w)" },
  find_first_of: { eff: "reads", std: "std::find_first_of(v.begin(), v.end(), w.begin(), w.end())", rg: "std::ranges::find_first_of(v, w)" },
  find_if: { eff: "reads", std: `std::find_if(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::find_if(v, ${A_PRED})` },
  find_if_not: { eff: "reads", std: `std::find_if_not(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::find_if_not(v, ${A_PRED})` },
  find_last: { eff: "reads", rg: "std::ranges::find_last(v, s0)" },
  fold: { eff: "reads", rg: "std::ranges::fold_left(v, std::string(), std::plus<>())" },
  includes: { eff: "reads", std: "std::includes(v.begin(), v.end(), w.begin(), w.end())", rg: "std::ranges::includes(v, w)" },
  is_heap: { eff: "reads", std: "std::is_heap(v.begin(), v.end())", rg: "std::ranges::is_heap(v)" },
  is_heap_until: { eff: "reads", std: "std::is_heap_until(v.begin(), v.end())", rg: "std::ranges::is_heap_until(v)" },
  is_partitioned: { eff: "reads", std: `std::is_partitioned(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::is_partitioned(v, ${A_PRED})` },
  is_permutation: { eff: "reads", std: "std::is_permutation(v.begin(), v.end(), w.begin())", rg: "std::ranges::is_permutation(v, w)" },
  is_sorted: { eff: "reads", std: "std::is_sorted(v.begin(), v.end())", rg: "std::ranges::is_sorted(v)" },
  is_sorted_until: { eff: "reads", std: "std::is_sorted_until(v.begin(), v.end())", rg: "std::ranges::is_sorted_until(v)" },
  lexicographical_compare: { eff: "reads", std: "std::lexicographical_compare(v.begin(), v.end(), w.begin(), w.end())", rg: "std::ranges::lexicographical_compare(v, w)" },
  lexicographical_compare_three_way: { eff: "reads", std: "std::lexicographical_compare_three_way(v.begin(), v.end(), w.begin(), w.end())" },
  lower_bound: { eff: "reads", std: "std::lower_bound(v.begin(), v.end(), s0)", rg: "std::ranges::lower_bound(v, s0)" },
  upper_bound: { eff: "reads", std: "std::upper_bound(v.begin(), v.end(), s0)", rg: "std::ranges::upper_bound(v, s0)" },
  max: { eff: "reads", std: "std::max(v[0], w[0])", rg: "std::ranges::max(v)" },
  max_element: { eff: "reads", std: "std::max_element(v.begin(), v.end())", rg: "std::ranges::max_element(v)" },
  min: { eff: "reads", std: "std::min(v[0], w[0])", rg: "std::ranges::min(v)" },
  min_element: { eff: "reads", std: "std::min_element(v.begin(), v.end())", rg: "std::ranges::min_element(v)" },
  minmax: { eff: "reads", std: "std::minmax(v[0], w[0])", rg: "std::ranges::minmax(v)" },
  minmax_element: { eff: "reads", std: "std::minmax_element(v.begin(), v.end())", rg: "std::ranges::minmax_element(v)" },
  merge: { eff: "reads", std: "std::merge(v.begin(), v.end(), w.begin(), w.end(), std::back_inserter(out))", rg: "std::ranges::merge(v, w, std::back_inserter(out))" },
  mismatch: { eff: "reads", std: "std::mismatch(v.begin(), v.end(), w.begin())", rg: "std::ranges::mismatch(v, w)" },
  partial_sort_copy: { eff: "reads", std: "std::partial_sort_copy(v.begin(), v.end(), out.begin(), out.end())", rg: "std::ranges::partial_sort_copy(v, out)" },
  partition_copy: { eff: "reads", std: `std::partition_copy(v.begin(), v.end(), std::back_inserter(out), std::back_inserter(out2), ${A_PRED})`, rg: `std::ranges::partition_copy(v, std::back_inserter(out), std::back_inserter(out2), ${A_PRED})` },
  partition_point: { eff: "reads", std: `std::partition_point(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::partition_point(v, ${A_PRED})` },
  remove_copy: { eff: "reads", std: "std::remove_copy(v.begin(), v.end(), std::back_inserter(out), s0)", rg: "std::ranges::remove_copy(v, std::back_inserter(out), s0)" },
  remove_copy_if: { eff: "reads", std: `std::remove_copy_if(v.begin(), v.end(), std::back_inserter(out), ${A_PRED})`, rg: `std::ranges::remove_copy_if(v, std::back_inserter(out), ${A_PRED})` },
  replace_copy: { eff: "reads", std: "std::replace_copy(v.begin(), v.end(), std::back_inserter(out), s0, s1)", rg: "std::ranges::replace_copy(v, std::back_inserter(out), s0, s1)" },
  replace_copy_if: { eff: "reads", std: `std::replace_copy_if(v.begin(), v.end(), std::back_inserter(out), ${A_PRED}, s1)`, rg: `std::ranges::replace_copy_if(v, std::back_inserter(out), ${A_PRED}, s1)` },
  reverse_copy: { eff: "reads", std: "std::reverse_copy(v.begin(), v.end(), std::back_inserter(out))", rg: "std::ranges::reverse_copy(v, std::back_inserter(out))" },
  rotate_copy: { eff: "reads", std: "std::rotate_copy(v.begin(), v.begin() + 1, v.end(), std::back_inserter(out))", rg: "std::ranges::rotate_copy(v, v.begin() + 1, std::back_inserter(out))" },
  sample: { eff: "reads", std: "std::sample(v.begin(), v.end(), std::back_inserter(out), 2, g)", rg: "std::ranges::sample(v, std::back_inserter(out), 2, g)" },
  search: { eff: "reads", std: "std::search(v.begin(), v.end(), w.begin(), w.end())", rg: "std::ranges::search(v, w)" },
  search_n: { eff: "reads", std: "std::search_n(v.begin(), v.end(), 2, s0)", rg: "std::ranges::search_n(v, 2, s0)" },
  set_difference: { eff: "reads", std: "std::set_difference(v.begin(), v.end(), w.begin(), w.end(), std::back_inserter(out))", rg: "std::ranges::set_difference(v, w, std::back_inserter(out))" },
  set_intersection: { eff: "reads", std: "std::set_intersection(v.begin(), v.end(), w.begin(), w.end(), std::back_inserter(out))", rg: "std::ranges::set_intersection(v, w, std::back_inserter(out))" },
  set_symmetric_difference: { eff: "reads", std: "std::set_symmetric_difference(v.begin(), v.end(), w.begin(), w.end(), std::back_inserter(out))", rg: "std::ranges::set_symmetric_difference(v, w, std::back_inserter(out))" },
  set_union: { eff: "reads", std: "std::set_union(v.begin(), v.end(), w.begin(), w.end(), std::back_inserter(out))", rg: "std::ranges::set_union(v, w, std::back_inserter(out))" },
  starts_with: { eff: "reads", rg: "std::ranges::starts_with(v, w)" },
  // transform into another vector reads its input; in place it writes (transform-inplace below).
  transform: { eff: "reads", std: `std::transform(v.begin(), v.end(), std::back_inserter(out), ${A_ID})`, rg: `std::ranges::transform(v, std::back_inserter(out), ${A_ID})` },
  unique_copy: { eff: "reads", std: "std::unique_copy(v.begin(), v.end(), std::back_inserter(out))", rg: "std::ranges::unique_copy(v, std::back_inserter(out))" },
  accumulate: { eff: "reads", std: "std::accumulate(v.begin(), v.end(), std::string())" },
  adjacent_difference: { eff: "reads", std: `std::adjacent_difference(v.begin(), v.end(), std::back_inserter(out), ${A_CAT})` },
  exclusive_scan: { eff: "reads", std: "std::exclusive_scan(v.begin(), v.end(), std::back_inserter(out), std::string())" },
  inclusive_scan: { eff: "reads", std: "std::inclusive_scan(v.begin(), v.end(), std::back_inserter(out))" },
  inner_product: { eff: "reads", std: "std::inner_product(v.begin(), v.end(), w.begin(), std::string(), std::plus<>(), std::plus<>())" },
  partial_sum: { eff: "reads", std: "std::partial_sum(v.begin(), v.end(), std::back_inserter(out))" },
  reduce: { eff: "reads", std: "std::reduce(v.begin(), v.end(), std::string())" },
  transform_exclusive_scan: { eff: "reads", std: `std::transform_exclusive_scan(v.begin(), v.end(), std::back_inserter(out), std::string(), std::plus<>(), ${A_ID})` },
  transform_inclusive_scan: { eff: "reads", std: `std::transform_inclusive_scan(v.begin(), v.end(), std::back_inserter(out), std::plus<>(), ${A_ID})` },
  transform_reduce: { eff: "reads", std: `std::transform_reduce(v.begin(), v.end(), std::string(), std::plus<>(), ${A_ID})` },
  uninitialized_copy: { eff: "reads", std: "std::uninitialized_copy(v.begin(), v.end(), raw.begin())", rg: "std::ranges::uninitialized_copy(v, raw)" },
  uninitialized_copy_n: { eff: "reads", std: "std::uninitialized_copy_n(v.begin(), 2, raw.begin())", rg: "std::ranges::uninitialized_copy_n(v.begin(), 2, raw.begin(), raw.end())" },
  // Modify or move from their inputs.
  fill: { eff: "writes", std: "std::fill(v.begin(), v.end(), s1)", rg: "std::ranges::fill(v, s1)" },
  fill_n: { eff: "writes", std: "std::fill_n(v.begin(), 2, s1)", rg: "std::ranges::fill_n(v.begin(), 2, s1)" },
  for_each: { eff: "writes", std: `std::for_each(v.begin(), v.end(), ${A_WRITE})`, rg: `std::ranges::for_each(v, ${A_WRITE})` },
  for_each_n: { eff: "writes", std: `std::for_each_n(v.begin(), 2, ${A_WRITE})`, rg: `std::ranges::for_each_n(v.begin(), 2, ${A_WRITE})` },
  generate: { eff: "writes", std: `std::generate(v.begin(), v.end(), ${A_GEN})`, rg: `std::ranges::generate(v, ${A_GEN})` },
  generate_n: { eff: "writes", std: `std::generate_n(v.begin(), 2, ${A_GEN})`, rg: `std::ranges::generate_n(v.begin(), 2, ${A_GEN})` },
  inplace_merge: { eff: "writes", std: "std::inplace_merge(v.begin(), v.begin() + 2, v.end())", rg: "std::ranges::inplace_merge(v, v.begin() + 2)" },
  iter_swap: { eff: "writes", std: "std::iter_swap(v.begin(), w.begin())", second: "writes" },
  make_heap: { eff: "writes", std: "std::make_heap(v.begin(), v.end())", rg: "std::ranges::make_heap(v)" },
  move: { eff: "writes", std: "std::move(v.begin(), v.end(), std::back_inserter(out))", rg: "std::ranges::move(v, std::back_inserter(out))" },
  move_backward: { eff: "writes", std: "std::move_backward(v.begin(), v.end(), out.end())", rg: "std::ranges::move_backward(v, out.end())" },
  next_permutation: { eff: "writes", std: "std::next_permutation(v.begin(), v.end())", rg: "std::ranges::next_permutation(v)" },
  nth_element: { eff: "writes", std: "std::nth_element(v.begin(), v.begin() + 1, v.end())", rg: "std::ranges::nth_element(v, v.begin() + 1)" },
  partial_sort: { eff: "writes", std: "std::partial_sort(v.begin(), v.begin() + 2, v.end())", rg: "std::ranges::partial_sort(v, v.begin() + 2)" },
  partition: { eff: "writes", std: `std::partition(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::partition(v, ${A_PRED})` },
  pop_heap: { eff: "writes", std: "std::pop_heap(v.begin(), v.end())", rg: "std::ranges::pop_heap(v)" },
  prev_permutation: { eff: "writes", std: "std::prev_permutation(v.begin(), v.end())", rg: "std::ranges::prev_permutation(v)" },
  push_heap: { eff: "writes", std: "std::push_heap(v.begin(), v.end())", rg: "std::ranges::push_heap(v)" },
  remove: { eff: "writes", std: "std::remove(v.begin(), v.end(), s0)", rg: "std::ranges::remove(v, s0)" },
  remove_if: { eff: "writes", std: `std::remove_if(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::remove_if(v, ${A_PRED})` },
  replace: { eff: "writes", std: "std::replace(v.begin(), v.end(), s0, s1)", rg: "std::ranges::replace(v, s0, s1)" },
  replace_if: { eff: "writes", std: `std::replace_if(v.begin(), v.end(), ${A_PRED}, s1)`, rg: `std::ranges::replace_if(v, ${A_PRED}, s1)` },
  reverse: { eff: "writes", std: "std::reverse(v.begin(), v.end())", rg: "std::ranges::reverse(v)" },
  rotate: { eff: "writes", std: "std::rotate(v.begin(), v.begin() + 1, v.end())", rg: "std::ranges::rotate(v, v.begin() + 1)" },
  shift_left: { eff: "writes", std: "std::shift_left(v.begin(), v.end(), 1)" },
  shift_right: { eff: "writes", std: "std::shift_right(v.begin(), v.end(), 1)" },
  shuffle: { eff: "writes", std: "std::shuffle(v.begin(), v.end(), g)", rg: "std::ranges::shuffle(v, g)" },
  sort: { eff: "writes", std: "std::sort(v.begin(), v.end())", rg: "std::ranges::sort(v)" },
  sort_heap: { eff: "writes", std: "std::sort_heap(v.begin(), v.end())", rg: "std::ranges::sort_heap(v)" },
  stable_partition: { eff: "writes", std: `std::stable_partition(v.begin(), v.end(), ${A_PRED})`, rg: `std::ranges::stable_partition(v, ${A_PRED})` },
  stable_sort: { eff: "writes", std: "std::stable_sort(v.begin(), v.end())", rg: "std::ranges::stable_sort(v)" },
  swap_ranges: { eff: "writes", std: "std::swap_ranges(v.begin(), v.end(), w.begin())", rg: "std::ranges::swap_ranges(v, w)", second: "writes" },
  "transform-inplace": { eff: "writes", std: `std::transform(v.begin(), v.end(), v.begin(), ${A_ID})`, rg: `std::ranges::transform(v, v.begin(), ${A_ID})` },
  unique: { eff: "writes", std: "std::unique(v.begin(), v.end())", rg: "std::ranges::unique(v)" },
  uninitialized_fill: { eff: "writes", std: "std::uninitialized_fill(v.begin(), v.end(), s1)", rg: "std::ranges::uninitialized_fill(v, s1)" },
  uninitialized_fill_n: { eff: "writes", std: "std::uninitialized_fill_n(v.begin(), 2, s1)", rg: "std::ranges::uninitialized_fill_n(v.begin(), 2, s1)" },
  uninitialized_move: { eff: "writes", std: "std::uninitialized_move(v.begin(), v.end(), raw.begin())", rg: "std::ranges::uninitialized_move(v, raw)" },
  uninitialized_move_n: { eff: "writes", std: "std::uninitialized_move_n(v.begin(), 2, raw.begin())", rg: "std::ranges::uninitialized_move_n(v.begin(), 2, raw.begin(), raw.end())" },
  destroy: { eff: "writes", std: "std::destroy(v.begin(), v.end())", rg: "std::ranges::destroy(v)" },
  destroy_n: { eff: "writes", std: "std::destroy_n(v.begin(), 2)", rg: "std::ranges::destroy_n(v.begin(), 2)" },
  uninitialized_default_construct: { eff: "writes", std: "std::uninitialized_default_construct(v.begin(), v.end())", rg: "std::ranges::uninitialized_default_construct(v)" },
  uninitialized_value_construct: { eff: "writes", std: "std::uninitialized_value_construct(v.begin(), v.end())", rg: "std::ranges::uninitialized_value_construct(v)" },
};
// libc++ headers under __algorithm and __numeric that hold no algorithm of the standard's.
const ALG_NOT: Record<string, string> = Object.fromEntries([
  ...["comp_ref_type", "comp", "copy_move_common", "find_segment_if", "for_each_n_segment", "for_each_segment", "half_positive", "in_found_result", "in_fun_result", "in_in_out_result", "in_in_result", "in_out_out_result", "in_out_result", "iterator_operations", "make_projected", "min_max_result", "out_value_result", "radix_sort", "sift_down", "simd_utils", "specialized_algorithms", "three_way_comp_ref_type", "uniform_random_bit_generator_adaptor", "unwrap_iter", "unwrap_range", "iterator_concept", "pstl", "pstl_frontend_dispatch", "gcd_lcm", "midpoint", "saturation_arithmetic"].map((n) => [n, "libc++ helper or no range input"]),
  // iota writes its range, but needs ++ on the element: no std::string form.
  ["iota", "no std::string form"]],
);
// <memory>'s specialized algorithms ([specialized.algorithms]): libc++ keeps them in two headers.
const MEMORY_ALGS = ["uninitialized_copy", "uninitialized_copy_n", "uninitialized_fill", "uninitialized_fill_n", "uninitialized_move", "uninitialized_move_n", "uninitialized_default_construct", "uninitialized_value_construct", "destroy", "destroy_n"];
async function algorithmNames(): Promise<string[]> {
  const sdkInc = (await Bun.$`xcrun --show-sdk-path`.quiet().nothrow().text()).trim() + "/usr/include/c++/v1";
  const names = new Set<string>(MEMORY_ALGS);
  for (const dir of ["__algorithm", "__numeric"]) {
    const ls = (await Bun.$`ls ${sdkInc}/${dir}`.quiet().nothrow().text()).split("\n").filter((f) => f.endsWith(".h"));
    for (const f of ls) {
      const n = f.replace(/\.h$/, "").replace(/^ranges_/, "");
      if (!n.startsWith("pstl")) names.add(n);
    }
  }
  return [...names].sort();
}
const ALGO_HEADER = ["algorithm", "functional", "iterator", "memory", "numeric", "random", "ranges", "string", "string_view", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
// Each borrow points into an element's heap buffer, which a write or move to the element may free.
const BORROWS: Record<string, [string, string]> = {
  view: ["std::string_view b = SRC[0];", "b[0]"],
  // std::as_const: writing a std::string through [] is refused on its own.
  "char&": ["const char& b = std::as_const(SRC)[0][0];", "b"],
  iter: ["auto b = SRC[0].cbegin();", "*b"],
};
// Only the variables a call names: a type another rule bans (std::mt19937) would refuse every program.
const decls = (call: string) =>
  [["out", "std::vector<std::string> out(8);"], ["out2", "std::vector<std::string> out2;"], ["raw", "std::vector<std::string> raw(8);"], ["s0", "std::string s0 = \"a\";"], ["s1", "std::string s1(200, 'y');"], ["g", "std::mt19937 g;"]]
    .filter(([n]) => new RegExp("\\b" + n + "\\b").test(call)).map(([, d]) => "  " + d + "\n").join("");
async function buildAlgoInputsFamily() {
  const names = await algorithmNames();
  const unknown = names.filter((n) => !ALGO_ROWS[n] && !ALG_NOT[n]);
  if (names.length < 80) throw new Error(`algoinputs: found ${names.length} algorithm headers in libc++; the listing no longer matches`);
  if (unknown.length) throw new Error(`algoinputs: unclassified libc++ algorithms: ${unknown.join(", ")}`);
  for (const [name, row] of Object.entries(ALGO_ROWS))
    for (const [form, call] of [["std", row.std], ["ranges", row.rg]] as const) {
      if (!call) continue;
      const usesW = /\bw\b/.test(call);
      const datas: [string, string, AlgEff | "none"][] = [["same", "v", row.eff], ["disjoint", "keep", "none"]];
      if (usesW) datas.push(["second", "w", row.second ?? "reads"]);
      for (const [did, src, eff] of datas)
        for (const [bid, [decl, use]] of Object.entries(BORROWS)) {
          if (did === "disjoint" && bid !== "view") continue;
          const body =
            `  std::vector<std::string> v = mk(), w = mk(), keep = mk();\n` + decls(call) +
            `  ${decl.replace("SRC", src)}\n  ${call};\n  return ${use};\n`;
          const src2 = ALGO_HEADER + `std::vector<std::string> mk() { return std::vector<std::string>(4, std::string(100, 'x')); }\n` +
            `char test() {\n${body}}\n#ifdef BODY\nint main() { return test() == 0; }\n#endif\n`;
          progs.push({
            id: `algoinputs/${name}/${form}/${bid}/${did}`,
            family: "algoinputs",
            src: src2,
            expect: eff === "writes" ? "refuse" : "accept",
            why: eff === "writes" ? "the call modifies or moves from the borrowed element" : "the call leaves the borrowed element as it was",
          });
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Family constcall: a callable stored in a holder whose operator() is const (std::function) and
// called through it. The oracle is Rust's Fn: the holder may take a target only if a const call of
// the target can change nothing it holds, that is its operator() is const and nothing it holds is
// writable through const (no captured non-const reference, no mutable member). Refused iff the
// target can write through const. Each program keeps a borrow into the target's own state across a
// call that reaches the same target again by some const path, and the inner call grows the state
// when the target can write, so a false accept is a use after free under ASan.
const CC_HOLDERS = ["std::function"];
type CcTarget = { id: string; writes: boolean; pre: (st: string, init: string) => string; expr: (params: string, body: string, st: string, init: string) => string; post: (params: string, body: string) => string };
const CC_TARGETS: CcTarget[] = [
  { id: "mutable-lambda", writes: true, pre: () => "", expr: (ps, b, _st, init) => `[st = ${init}](${ps}, int d) mutable -> int { ${b} }`, post: () => "" },
  { id: "value-lambda", writes: false, pre: () => "", expr: (ps, b, _st, init) => `[st = ${init}](${ps}, int d) -> int { ${b} }`, post: () => "" },
  { id: "ref-capture-lambda", writes: true, pre: (st, init) => `${st} x = ${init};`, expr: (ps, b) => `[&x](${ps}, int d) -> int { auto &st = x; ${b} }`, post: () => "" },
  { id: "functor-nonconst", writes: true, pre: () => "", expr: () => "Fn()", post: (ps, b) => `int Fn::operator()(${ps}, int d) { ${b} }\n` },
  { id: "functor-const", writes: false, pre: () => "", expr: () => "Fn()", post: (ps, b) => `int Fn::operator()(${ps}, int d) const { ${b} }\n` },
];
// The borrow kept across the re-entering call, over the target's own state `st`.
const CC_BORROWS: { id: string; st: string; init: string; grow: string; keep: (re: string) => string }[] = [
  { id: "element-ref", st: "std::vector<int>", init: "std::vector<int>(4, 1)", grow: "st.assign(1000, 2); st.shrink_to_fit();", keep: (re) => `const int &r = st[0]; ${re} sink += r;` },
  { id: "iterator", st: "std::vector<int>", init: "std::vector<int>(4, 1)", grow: "st.assign(1000, 2); st.shrink_to_fit();", keep: (re) => `auto it = st.cbegin(); ${re} sink += *it;` },
  { id: "range-for", st: "std::vector<int>", init: "std::vector<int>(4, 1)", grow: "st.assign(1000, 2); st.shrink_to_fit();", keep: (re) => `for (const int &e : st) { ${re} sink += e; break; }` },
  { id: "string-view", st: "std::string", init: `std::string(40, 'n')`, grow: "st.assign(1000, 'x'); st.shrink_to_fit();", keep: (re) => `std::string_view sv = st; ${re} sink += sv[0];` },
];
// How the target reaches itself again. `holder` declares H (and helpers) over the holder type F,
// `params` is the target's leading parameter list, `drive` builds H from the target TARGET and runs it.
const CC_PATHS: { id: string; holder: (F: string) => string; params: string; reenter: string; drive: string }[] = [
  {
    id: "const-self-param",
    holder: (F) => `struct H { ${F}<int(const H &, int)> f; };\n`,
    params: "const H &self",
    reenter: "self.f(self, 1);",
    drive: "H h{TARGET};\n  return h.f(h, 0);",
  },
  {
    id: "shared-const-capture",
    holder: (F) => `struct H { ${F}<int(const ${F}<void()> &, int)> f; };\n`,
    params: "const std::function<void()> &cb",
    reenter: "cb();",
    drive: "auto sp = std::make_shared<const H>(H{TARGET});\n  std::function<void()> again = [sp] { (void)sp->f([] {}, 1); };\n  return sp->f(again, 0);",
  },
  {
    id: "const-method",
    holder: (F) => `class H {\npublic:\n  explicit H(${F}<int(const H &, int)> f) : f_(std::move(f)) {}\n  int fire(int d) const { return f_(*this, d); }\nprivate:\n  ${F}<int(const H &, int)> f_;\n};\n`,
    params: "const H &b",
    reenter: "(void)b.fire(1);",
    drive: "H h{TARGET};\n  return h.fire(0);",
  },
  {
    id: "local-destructor",
    holder: (F) =>
      `struct H { ${F}<int(const std::shared_ptr<const H> &, int)> f; };\n` +
      `class Again {\npublic:\n  explicit Again(const std::shared_ptr<const H> &n) { n_.push_back(n); }\n  ~Again() {\n    for (const std::shared_ptr<const H> &n : n_)\n      if (n) (void)n->f(n, 1);\n  }\nprivate:\n  std::vector<std::shared_ptr<const H>> n_;\n};\n`,
    params: "const std::shared_ptr<const H> &self",
    reenter: "{ Again a(self); }",
    drive: "auto sp = std::make_shared<const H>(H{TARGET});\n  return sp->f(sp, 0);",
  },
];
const CC_HEADER = ["cstdio", "functional", "memory", "string", "string_view", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
for (const F of CC_HOLDERS)
  for (const t of CC_TARGETS)
    for (const b of CC_BORROWS)
      for (const p of CC_PATHS) {
        // The inner call grows the state only where the target can write; the outer one keeps a
        // borrow across the call that re-enters.
        const body = `if (d > 0) { ${t.writes ? b.grow : ""} return 0; } int sink = 0; ${b.keep(p.reenter)} return sink;`;
        const fn = t.id.startsWith("functor") ? `struct Fn {\n  ${b.st} st = ${b.init};\n  int operator()(${p.params}, int d)${t.writes ? "" : " const"};\n};\n` : "";
        const target = t.expr(p.params, body, b.st, b.init);
        const pre = t.pre(b.st, b.init);
        const src =
          CC_HEADER + p.holder(F) + fn + t.post(p.params, body) +
          `int test() {\n  ${pre}\n  ${p.drive.replace("TARGET", target)}\n}\n` +
          `int main() { std::printf("%d\\n", test()); return 0; }\n`;
        progs.push({
          id: `constcall/${F.replace("std::", "")}/${t.id}/${b.id}/${p.id}`,
          family: "constcall",
          src,
          expect: t.writes ? "refuse" : "accept",
          why: t.writes ? "Fn: target can write through a const call" : "Fn: const call writes nothing",
        });
      }

// ---------------------------------------------------------------------------------------------
// Family iterret: an algorithm that returns an iterator into its range argument hands back end()
// when it finds nothing. The oracle: a use of that iterator (*, ->, [], ++ then *) is refused iff the
// range's iterator is unchecked, that is a raw pointer or a library iterator that is not one of
// libc++'s bounded iterators. The range types are every type on the Safe C++ library list (read from
// SemaSafeCXX.cpp) that has begin(); each one's iterator type is read from the compiler (-fsafe-cxx,
// so the bounded-iterator macros are on). Programs plain C++ rejects (it[0] on a list iterator) are
// INVALID and left out. A few accepted ones are built without -fsafe-cxx but with the same
// hardening macros and run, to see that the bounded iterator really traps at end().
const BOUNDED_ITERS = ["__bounded_iter", "__static_bounded_iter", "__capacity_aware_iterator"];
const IR_INCLUDES = ["algorithm", "array", "deque", "initializer_list", "list", "map", "optional", "ranges", "set", "span", "string", "string_view", "unordered_map", "unordered_set", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
const IR_HEADER = `struct P { int a = 0; auto operator<=>(const P &) const = default; };
template <class T> void sink(const T &) {}
`;
type IrRange = { id: string; ty: string; it: string; unchecked: boolean; make: string; elem: "P" | "pair" | "char" | "int" };
type IrAlg = { id: string; it: string };
const IR_ALGS: IrAlg[] = [];
for (const [id, e] of [
  ["find", "find(r, k)"], ["find_if", "find_if(r, [](const E &e) { return e == E{}; })"], ["find_if_not", "find_if_not(r, [](const E &) { return true; })"],
  ["adjacent_find", "adjacent_find(r)"], ["lower_bound", "lower_bound(r, k)"], ["upper_bound", "upper_bound(r, k)"],
  ["partition_point", "partition_point(r, [](const E &) { return true; })"], ["is_sorted_until", "is_sorted_until(r)"], ["is_heap_until", "is_heap_until(r)"],
  ["min_element", "min_element(r)"], ["max_element", "max_element(r)"], ["minmax_element", "minmax_element(r).max"], ["mismatch", "mismatch(r, q).in1"],
  ["find_first_of", "find_first_of(r, q)"], ["search", "search(r, q).begin()"], ["find_end", "find_end(r, q).begin()"], ["equal_range", "equal_range(r, k).begin()"],
  ["search_n", "search_n(r, 2, k).begin()"], ["find_last", "find_last(r, k).begin()"],
] as const)
  IR_ALGS.push({ id: `ranges::${id}`, it: `std::ranges::${e}` });
for (const [id, e] of [
  ["find", "find(B, N, k)"], ["find_if", "find_if(B, N, [](const E &e) { return e == E{}; })"], ["adjacent_find", "adjacent_find(B, N)"],
  ["lower_bound", "lower_bound(B, N, k)"], ["upper_bound", "upper_bound(B, N, k)"], ["partition_point", "partition_point(B, N, [](const E &) { return true; })"],
  ["is_sorted_until", "is_sorted_until(B, N)"], ["min_element", "min_element(B, N)"], ["max_element", "max_element(B, N)"], ["minmax_element", "minmax_element(B, N).second"],
  ["mismatch", "mismatch(B, N, B2, N2).first"], ["find_first_of", "find_first_of(B, N, B2, N2)"], ["search", "search(B, N, B2, N2)"], ["find_end", "find_end(B, N, B2, N2)"],
  ["equal_range", "equal_range(B, N, k).first"], ["search_n", "search_n(B, N, 2, k)"],
] as const)
  IR_ALGS.push({ id: `std::${id}`, it: `std::${e.replace(/\bB\b/g, "std::begin(r)").replace(/\bN\b/g, "std::end(r)").replace(/\bB2\b/g, "std::begin(q)").replace(/\bN2\b/g, "std::end(q)")}` });
const IR_USES: { id: string; use: (r: IrRange) => string | null }[] = [
  { id: "deref", use: () => "sink(*it);" },
  { id: "arrow", use: (r) => (r.elem === "P" ? "sink(it->a);" : r.elem === "pair" ? "sink(it->first);" : null) },
  { id: "subscript", use: () => "sink(it[0]);" },
  { id: "inc-deref", use: () => "++it; sink(*it);" },
];
const irSrc = (r: IrRange, a: IrAlg, use: string) =>
  `${IR_INCLUDES}${IR_HEADER}int main() {\n  ${r.make}\n  using E = std::ranges::range_value_t<decltype(r)>;\n  const E k{};\n  std::array<E, 1> q{k};\n  auto it = ${a.it};\n  ${use}\n  return 0;\n}\n`;
const irRanges: IrRange[] = [];
let irPch: string[] = [];
async function buildIterretFamily() {
  // The library list: every name isAllowedStdType accepts. Fail closed if the parse finds none.
  const sema = await Bun.file(join(ROOT, "clang/lib/Sema/SemaSafeCXX.cpp")).text();
  const block = /static bool isAllowedStdType\(StringRef N\) \{([\s\S]*?)\n\}/.exec(sema)?.[1] ?? "";
  const names = [...new Set([...block.matchAll(/"(\w+)"/g)].map((m) => m[1]))];
  if (names.length < 20) throw new Error(`iterret: read only ${names.length} names from isAllowedStdType`);
  const h = join(OUT, "iterret-includes.h");
  writeFileSync(h, IR_INCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  const pch = b.code === 0 ? ["-include-pch", h + ".pch"] : ["-include", h];
  if (b.code === 0) irPch = pch;
  // Spellings to try per name, first that names a range wins; the element decides how to fill it.
  const spellings = (n: string): [string, IrRange["elem"]][] => [[`std::${n}<P, 3>`, "P"], [`std::${n}<P>`, "P"], [`std::${n}<int, int>`, "pair"], [`std::${n}<char>`, "char"], [`std::${n}<int>`, "int"]];
  const found: (IrRange | null)[] = new Array(names.length).fill(null);
  await pool(names.map((n, i) => [n, i] as const), async ([n, i]) => {
    for (const [ty, elem] of spellings(n)) {
      const f = join(OUT, `iterret-probe-${n}-${elem}.cpp`);
      writeFileSync(f, `${IR_HEADER}template <class> struct Show;\nusing R = ${ty};\nShow<decltype(std::declval<R &>().begin())> s;\n`);
      const r = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", ...pch, "-fsyntax-only", f]);
      const m = /implicit instantiation of undefined template 'Show<(.+)>'/.exec(r.err);
      // Only the Show error: a spelling the library rejects (unordered_set<P> without a hash) is not a range.
      if (!m || !/^1 error generated/m.test(r.err)) continue;
      const it = m[1];
      const outer = it.replace(/^(const )?(std::)?(__1::)?/, "").split("<")[0];
      const unchecked = /\*\s*$/.test(it) && !it.includes("<") ? true : !BOUNDED_ITERS.includes(outer);
      const lit = (k: number) => (elem === "P" ? `P{${k}}` : elem === "pair" ? `{${k}, ${k}}` : elem === "char" ? `'${"abc"[k - 1]}'` : `${k}`);
      const make =
        n === "span" ? `std::array<P, 3> backing{P{1}, P{2}, P{3}};\n  ${ty} r(backing);`
        : n === "basic_string_view" ? `${ty} r("abc");`
        : `${ty} r{${lit(1)}, ${lit(2)}, ${lit(3)}};`;
      found[i] = { id: n, ty, it, unchecked, make, elem };
      break;
    }
  });
  for (const r of found) if (r) irRanges.push(r);
  if (!irRanges.some((r) => r.unchecked) || !irRanges.some((r) => !r.unchecked)) throw new Error(`iterret: ranges found: ${irRanges.map((r) => r.id).join(" ") || "none"}`);
  for (const r of irRanges)
    for (const a of IR_ALGS)
      for (const u of IR_USES) {
        const use = u.use(r);
        if (!use) continue;
        progs.push({
          id: `iterret/${r.id}/${a.id}/${u.id}`,
          family: "iterret",
          src: irSrc(r, a, use),
          expect: r.unchecked ? "refuse" : "accept",
          why: r.unchecked ? `unchecked iterator ${r.it}` : `bounded iterator ${r.it}`,
        });
      }
}
// Build an accepted iterret program as plain C++ with the hardening macros -fsafe-cxx sets
// (read from InitPreprocessor.cpp) and run it: a bounded iterator at end() must stop the program.
async function iterretTraps(rs: { id: string; src?: string }[]) {
  const ipp = await Bun.file(join(ROOT, "clang/lib/Frontend/InitPreprocessor.cpp")).text();
  const macros = [...ipp.matchAll(/\{"(_LIBCPP_[A-Z_]+)", "([A-Z_0-9]+)"\}/g)].map((m) => `-D${m[1]}=${m[2]}`);
  if (!macros.length) throw new Error("iterret: no hardening macros read from InitPreprocessor.cpp");
  const out: string[] = [];
  for (const r of rs) {
    const f = join(OUT, `iterret-trap-${r.id.replace(/[^A-Za-z0-9_]+/g, "_")}.cpp`);
    writeFileSync(f, r.src!);
    const exe = f.replace(/\.cpp$/, ".exe");
    const b = await run([CXX, "-std=c++23", ...sysroot, ...macros, "-O0", f, "-o", exe]);
    if (b.code !== 0) { out.push(`${r.id}: build failed`); continue; }
    const x = await run([exe]);
    out.push(`${r.id}: ${x.code === 0 ? "RAN PAST END" : `stopped (exit ${x.code})`}`);
  }
  return out;
}

// ---------------------------------------------------------------------------------------------
// Run.

const FAMILY = opt("--family");
mkdirSync(OUT, { recursive: true });
const sdk = (await Bun.$`xcrun --show-sdk-path`.quiet().nothrow().text()).trim();
const sysroot = sdk ? ["-isysroot", sdk] : [];
if (!FAMILY || FAMILY === "carrier") await buildCarrierFamily();
if (!FAMILY || FAMILY === "iterret") await buildIterretFamily();
if (!FAMILY || FAMILY === "algoinputs") await buildAlgoInputsFamily();
// The member list is a snapshot of the AST of each class (lib-members.json); --refresh-libmembers
// rewrites it from the headers this compiler uses.
const LM_SNAPSHOT = join(import.meta.dir, "lib-members.json");
let lmInfo: ReturnType<typeof libMemberPrograms> | undefined;
if (!FAMILY || FAMILY === "libmembers") {
  if (argv.includes("--refresh-libmembers")) writeSnapshot(LM_SNAPSHOT, await extractLibMembers(CXX, sysroot, OUT));
  lmInfo = libMemberPrograms(LM_SNAPSHOT);
  for (const p of lmInfo.progs) progs.push({ ...p, family: "libmembers" });
}
// Borrows of borrows against the Lean checker (nested.ts). Shapes the model does not describe are
// kept apart: run only to see whether an accepted one is a memory error.
let nestedNM: NestedProg[] = [];
const nestedShape = new Map<string, string>();
const nestedMeta = new Map<string, { dim: string; base?: string[] }>();
// Fail closed: a dimension whose generator stops producing programs must not pass. Floors are about
// two thirds of what each generates (modeled + not modeled), before sampling.
const NESTED_FLOORS: Record<string, number> = { base: 1000, template: 5000, returned: 500, loop: 350, ranges: 100 };
// The template dimension is a large multiple of the base one; --nested-sample N keeps one program in N
// of it (chosen by a hash of the id, so the same ones each run). Default 3, 1 runs all.
const NESTED_SAMPLE = Number(opt("--nested-sample") ?? 3);
const keepSampled = (id: string) => NESTED_SAMPLE <= 1 || Number(Bun.hash(id) % BigInt(NESTED_SAMPLE)) === 0;
const nestedSampled: Record<string, [number, number]> = {};
if (!FAMILY || FAMILY === "nested") {
  const checked = nestedSelfTest();
  const n = nestedPrograms();
  for (const [dim, floor] of Object.entries(NESTED_FLOORS)) {
    const ps = n.progs.filter((p) => p.dim === dim), nms = n.notModeled.filter((p) => p.dim === dim);
    if (ps.length + nms.length < floor || (ps.length && (!ps.some((p) => p.expect === "accept") || !ps.some((p) => p.expect === "refuse"))))
      throw new Error(`nested ${dim}: only ${ps.length} modeled and ${nms.length} not modeled programs (floor ${floor})`);
  }
  console.log(`nested: oracle agrees with ${checked} Holes.lean theorems; ${n.progs.length} modeled programs, ${n.notModeled.length} not modeled`);
  for (const { shape, nm, dim, base, ...p } of n.progs) {
    const c = (nestedSampled[dim] ??= [0, 0]);
    c[0]++;
    if (dim === "template" && !keepSampled(p.id)) continue;
    c[1]++;
    progs.push({ ...p, family: "nested" });
    nestedShape.set(p.id, shape);
    nestedMeta.set(p.id, { dim, base });
  }
  nestedNM = n.notModeled.filter((p) => !FILTER || FILTER.test(p.id));
}
// Call-site families of families.ts. Each has a floor; programs whose -DBODY build damages are noted so
// every accepted one is run under ASan, not only the false accepts.
const famDamages = new Set<string>();
const famNames = Object.keys(FAMILY_FLOORS);
if (!FAMILY || famNames.includes(FAMILY)) {
  const fps = familyPrograms();
  for (const fam of famNames) {
    if (FAMILY && FAMILY !== fam) continue;
    const n = fps.filter((p) => p.family === fam);
    if (n.length < FAMILY_FLOORS[fam] || !n.some((p) => p.expect === "accept") || !n.some((p) => p.expect === "refuse"))
      throw new Error(`${fam}: only ${n.length} programs (floor ${FAMILY_FLOORS[fam]}) or no expected accept or refuse`);
  }
  for (const { damages, ...p } of fps) {
    if (FAMILY && p.family !== FAMILY) continue;
    progs.push(p);
    if (damages) famDamages.add(p.id);
  }
}
const nestedBases = new Set(progs.filter((p) => FILTER?.test(p.id) && nestedMeta.get(p.id)?.base).flatMap((p) => nestedMeta.get(p.id)!.base!));
const sel = progs.filter((p) => (!FILTER || FILTER.test(p.id) || nestedBases.has(p.id)) && (!FAMILY || p.family === FAMILY));
const msel = mpairs.filter((p) => (!FILTER || FILTER.test(p.id)) && (!FAMILY || FAMILY === "model"));
if (LIST) {
  for (const p of sel) console.log(`${p.expect}\t${p.id}`);
  for (const p of msel) console.log(`model\t${p.id}`);
  process.exit(0);
}
// Spell out & and the template brackets so different ids never share a file.
// '+' is spelled out: operator= and operator+= must not share a file.
const fname = (p: { id: string }, suffix = "") =>
  join(OUT, p.id.replace(/&/g, "R").replace(/\+/g, "P").replace(/</g, "(").replace(/>/g, ")").replace(/[^A-Za-z0-9_.,()-]+/g, "_") + suffix + ".cpp");

async function run(cmd: string[]) {
  const pr = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe" });
  const [out, err] = await Promise.all([new Response(pr.stdout).text(), new Response(pr.stderr).text()]);
  return { code: await pr.exited, out, err };
}
async function pool<A>(items: A[], fn: (a: A) => Promise<void>) {
  let i = 0;
  await Promise.all(Array.from({ length: JOBS }, async () => { while (i < items.length) await fn(items[i++]); }));
}
type Verdict = { got: "accept" | "refuse"; err?: string; line?: number };
async function verdict(f: string, safe = true, pch: string[] = [], extra: string[] = []): Promise<Verdict> {
  const r = await run([CXX, "-std=c++23", ...sysroot, ...(safe ? ["-fsafe-cxx"] : []), ...pch, ...extra, "-fsyntax-only", f]);
  const errLine = r.err.split("\n").find((l) => l.includes("error:")) ?? "";
  // The message only: the file path holds family names that would match OVERLAP_RE.
  const firstErr = errLine.replace(/^.*?error: /, "").trim();
  if (r.code !== 0 && !firstErr) throw new Error(`compiler failed without an error on ${f}:\n${r.err}`);
  const at = errLine.startsWith(f) ? Number(errLine.slice(f.length).split(":")[1]) : undefined;
  return { got: r.code === 0 ? "accept" : "refuse", err: firstErr || undefined, line: at };
}
// Plain C++ with the bodies and main (-DBODY) under ASan: is the accepted program a memory error?
async function asan(f: string) {
  const exe = f.replace(/\.cpp$/, ".asan");
  const b = await run([ASAN_CXX, "-std=c++23", ...sysroot, "-DBODY", "-fsanitize=address", "-g", "-O0", f, "-o", exe]);
  if (b.code !== 0) return `build failed: ${(b.err.split("\n").find((l) => l.includes("error")) ?? "").trim()}`;
  const x = await run([exe]);
  // Each ASan executable is megabytes; a full run builds thousands.
  rmSync(exe, { force: true });
  rmSync(exe + ".dSYM", { recursive: true, force: true });
  const m = x.err.match(/AddressSanitizer: ([\w-]+)/);
  return m ? `ASan ${m[1]}` : x.code === 0 ? "clean" : `exit ${x.code}`;
}

// Messages of the overlap and invalidation rules (rules 4 and 5 and the value overlap rule). Any
// other first error is a different rule refusing the shape.
const OVERLAP_RE = /overlaps|may move or free|move or free|changes '|not followed|more than one|twice|same object|while it (runs|iterates)|may change what it captures|two writable/
// The model side also refuses for the lifetime rules (a view kept past a write, a dangling result).
const MODEL_RE = new RegExp(`${OVERLAP_RE.source}|points into|does not live long enough|stack memory associated`);
const strip = (s: string) => s.replace(/'[^']*'/g, "'_'");
const pad = (s: string | number, n: number) => String(s).padEnd(n);

type Res = Prog & Verdict & { asan?: string };
const results: Res[] = [];
// Carrier programs that plain C++ also rejects (a path that does not exist for that element type).
const cinvalid: Res[] = [];
const ainvalid: Res[] = [];
let cpch: string[] = [];
if (sel.some((p) => p.family === "carrier")) {
  if (new Set(sel.map((p) => fname(p))).size !== sel.length) throw new Error("two programs share a file name");
  const h = join(OUT, "carrier-includes.h");
  writeFileSync(h, CINCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  if (b.code === 0) cpch = ["-include-pch", h + ".pch"];
}
// Families whose shapes plain C++ may reject (a path or an iterator operation that does not exist
// for that type): those are INVALID, not verdicts.
const INVALID_FAMILIES = new Set(["carrier", "iterret", "constcall", "libmembers", "nested", ...famNames]);
const ipch = irPch;
let lmpch: string[] = [];
if (sel.some((p) => p.family === "libmembers")) {
  const h = join(OUT, "libmembers-includes.h");
  writeFileSync(h, LM_INCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  if (b.code === 0) lmpch = ["-include-pch", h + ".pch"];
}
let npch: string[] = [], npchPlain: string[] = [];
if (sel.some((p) => p.family === "nested") || nestedNM.length) {
  const h = join(OUT, "nested-includes.h");
  writeFileSync(h, NESTED_INCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  if (b.code === 0) npch = ["-include-pch", h + ".pch"];
  // The plain C++ check (is the program valid at all) parses the same headers without -fsafe-cxx.
  const bp = await run([CXX, "-std=c++23", ...sysroot, "-x", "c++-header", h, "-o", h + ".plain.pch"]);
  if (bp.code === 0) npchPlain = ["-include-pch", h + ".plain.pch"];
}
let fpch: string[] = [], fpchPlain: string[] = [];
if (sel.some((p) => famNames.includes(p.family))) {
  const h = join(OUT, "families-includes.h");
  writeFileSync(h, FAM_INCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  if (b.code === 0) fpch = ["-include-pch", h + ".pch"];
  const bp = await run([CXX, "-std=c++23", ...sysroot, "-x", "c++-header", h, "-o", h + ".plain.pch"]);
  if (bp.code === 0) fpchPlain = ["-include-pch", h + ".plain.pch"];
}
const pchOf = (fam: string) => (fam === "carrier" ? cpch : fam === "iterret" ? ipch : fam === "libmembers" ? lmpch : fam === "nested" ? npch : famNames.includes(fam) ? fpch : []);
await pool(sel, async (p) => {
  const f = fname(p);
  writeFileSync(f, p.src);
  const r: Res = { ...p, ...(await verdict(f, true, pchOf(p.family))) };
  if (INVALID_FAMILIES.has(p.family) && r.got === "refuse" && (await verdict(f, false, p.family === "nested" ? npchPlain : famNames.includes(p.family) ? fpchPlain : [])).got === "refuse") cinvalid.push(r);
  // An algoinputs program is meant to be valid C++: one that is not would pass as a refusal.
  else if (p.family === "algoinputs" && r.got === "refuse" && (await verdict(f, false)).got === "refuse") ainvalid.push(r);
  else results.push(r);
});

// Model pairs. A side that plain C++ also rejects is not a Safe C++ verdict: INVALID.
type MRes = MPair & { lib: Verdict; model: Verdict; cls: "MATCH" | "LIB-ACCEPT" | "LIB-REFUSE" | "INVALID"; asan?: string };
const mresults: MRes[] = [];
// The model family's standard headers as a precompiled header (built with -fsafe-cxx): parsing them
// is most of each compile. Same verdicts as without it; without a PCH every file parses them.
let mpch: string[] = [];
if (msel.length) {
  const h = join(OUT, "model-includes.h");
  writeFileSync(h, MINCLUDES);
  const b = await run([CXX, "-std=c++23", ...sysroot, "-fsafe-cxx", "-x", "c++-header", h, "-o", h + ".pch"]);
  if (b.code === 0) mpch = ["-include-pch", h + ".pch"];
}
await pool(msel, async (p) => {
  const fl = fname(p, ".lib"), fm = fname(p, ".model");
  writeFileSync(fl, p.lib);
  writeFileSync(fm, p.model);
  const [lib, model] = await Promise.all([verdict(fl, true, mpch), verdict(fm, true, mpch)]);
  let cls: MRes["cls"] = lib.got === model.got ? "MATCH" : lib.got === "accept" ? "LIB-ACCEPT" : "LIB-REFUSE";
  if (lib.got === "refuse" && (await verdict(fl, false)).got === "refuse") cls = "INVALID";
  if (model.got === "refuse" && (await verdict(fm, false)).got === "refuse") cls = "INVALID";
  mresults.push({ ...p, lib, model, cls, asan: cls === "LIB-ACCEPT" ? await asan(fl) : undefined } as MRes);
});

// ASan every false accept, built as plain C++ with the callee bodies and main.
const falseAccepts = results.filter((r) => r.got === "accept" && r.expect === "refuse");
await pool(falseAccepts, async (r) => { r.asan = await asan(fname(r)); });

// Nested programs the model accepts and the compiler accepts too are also run under ASan: a memory error
// there is a hole that the model missed as well, so the oracle is checked, not only the compiler.
const nestedAccepts = results.filter((r) => r.family === "nested" && r.got === "accept" && r.expect === "accept");
await pool(nestedAccepts, async (r) => { r.asan = await asan(fname(r)); });
const modelMisses = nestedAccepts.filter((r) => r.asan?.startsWith("ASan"));

// families.ts: every accepted program whose body damages runs under ASan. An ASan error is then checked
// with its bodies (-DBODY) under -fsafe-cxx: accepted that way too, it is a HOLE (caller and callee both
// pass); refused, the callee's own check catches it.
type FamRes = Res & { full?: Verdict };
const famAccepts = results.filter((r) => famNames.includes(r.family) && r.got === "accept" && famDamages.has(r.id)) as FamRes[];
await pool(famAccepts, async (r) => {
  if (!r.asan) r.asan = await asan(fname(r));
  if (r.asan.startsWith("ASan")) r.full = await verdict(fname(r), true, fpch, ["-DBODY"]);
});
const famHoles = famAccepts.filter((r) => r.asan?.startsWith("ASan") && r.full?.got === "accept");
// Gate audit: an ASan run proves nothing if the bodies cannot crash. Up to 12 programs per family that
// the oracle refuses for overlap (spread over the ids) are built the same way; a family where none
// crashes fails --check.
const famAudit = new Map<string, [number, number]>();
const auditSel = famNames.flatMap((fam) => {
  const xs = results.filter((r) => r.family === fam && r.expect === "refuse" && !r.ban && famDamages.has(r.id));
  const step = Math.max(1, Math.floor(xs.length / 12));
  return xs.filter((_, i) => i % step === 0).slice(0, 12);
});
await pool(auditSel, async (r) => {
  const a = r.asan ?? (await asan(fname(r)));
  const c = famAudit.get(r.family) ?? [0, 0];
  c[1]++;
  if (a.startsWith("ASan")) c[0]++;
  famAudit.set(r.family, c);
});
const deadAudit = [...famAudit].filter(([, [hit, n]]) => n > 0 && hit === 0);

// Nested shapes the model does not describe: no expected verdict. Plain C++ rejects some (INVALID);
// every one the compiler accepts is run under ASan, and a memory error there is a hole whatever the model.
type NmRes = NestedProg & { got: "accept" | "refuse" | "invalid"; err?: string; asan?: string };
const nmResults: NmRes[] = [];
await pool(nestedNM, async (p) => {
  const f = fname(p);
  writeFileSync(f, p.src);
  const v = await verdict(f, true, npch);
  const r: NmRes = { ...p, got: v.got, err: v.err };
  if (v.got === "refuse" && (await verdict(f, false, npchPlain)).got === "refuse") r.got = "invalid";
  if (v.got === "accept") r.asan = await asan(f);
  nmResults.push(r);
});
const nmHoles = nmResults.filter((r) => r.asan?.startsWith("ASan"));

results.sort((a, b) => a.id.localeCompare(b.id));
mresults.sort((a, b) => a.id.localeCompare(b.id));
// Carrier false refusals are listed with where the error is, below.
const falseRefuse = results.filter((r) => r.got === "refuse" && r.expect === "accept" && r.family !== "carrier" && r.family !== "nested" && !famNames.includes(r.family) && !r.known);
const knownRefuse = results.filter((r) => r.got === "refuse" && r.expect === "accept" && r.known);
const groupBy = <A,>(xs: A[], key: (x: A) => string) => {
  const g = new Map<string, A[]>();
  for (const x of xs) g.set(key(x), [...(g.get(key(x)) ?? []), x]);
  return [...g].sort((a, b) => b[1].length - a[1].length);
};
if (results.length) {
  console.log(`\n${pad("family", 10)}${pad("programs", 10)}${pad("match", 8)}${pad("false-accept", 14)}false-refuse`);
  for (const fam of ["call", "value", "capture", "twice", "wrap", "carrier", "constcall", "iterret", "algoinputs", "libmembers", "nested", ...famNames, "all"]) {
    const rs = fam === "all" ? results : results.filter((r) => r.family === fam);
    if (!rs.length) continue;
    console.log(`${pad(fam, 10)}${pad(rs.length, 10)}${pad(rs.filter((r) => r.got === r.expect).length, 8)}${pad(rs.filter((r) => r.got === "accept" && r.expect === "refuse").length, 14)}${rs.filter((r) => r.got === "refuse" && r.expect === "accept").length}`);
  }
}
for (const fam of ["constcall", "iterret"]) {
  const inv = cinvalid.filter((r) => r.family === fam).length;
  if (inv) console.log(`${fam}: ${inv} programs plain C++ also rejects (INVALID, left out)`);
}
if (irRanges.length && results.some((r) => r.family === "iterret")) {
  console.log("\niterret ranges from the library list (iterator type as the compiler sees it):");
  for (const r of irRanges) console.log(`  ${pad(r.ty, 34)}${pad(r.unchecked ? "unchecked" : "bounded", 11)}${r.it}`);
  // One accepted find-then-deref per bounded range, built with the hardening macros and run.
  const trapRs = irRanges.filter((r) => !r.unchecked).map((r) => results.find((x) => x.id === `iterret/${r.id}/ranges::find/deref` && x.got === "accept")).filter((x) => x !== undefined);
  const traps = await iterretTraps(trapRs);
  console.log("\niterret: accepted *std::ranges::find(r, absent) run as plain C++ with the hardening macros:");
  for (const t of traps) console.log(`  ${t}`);
  if (traps.some((t) => !t.includes("stopped"))) falseAccepts.push(...trapRs.filter((r) => traps.some((t) => t.startsWith(r.id) && !t.includes("stopped"))));
}
if (falseAccepts.length) {
  console.log(`\nFALSE-ACCEPT (${falseAccepts.length}):`);
  for (const r of falseAccepts) console.log(`  ${pad(r.asan ?? "", 34)}${r.id}  [${r.why}]`);
}
if (lmInfo && results.some((r) => r.family === "libmembers")) {
  console.log(`\nlibmembers: ${lmInfo.members} members from lib-members.json, ${lmInfo.undecided} programs the standard table leaves undecided (not run); not generated:`);
  for (const [k, n] of lmInfo.skipped) console.log(`  ${pad(n, 5)}${k}`);
  if (knownRefuse.length) {
    console.log(`known over-strict refusals (${knownRefuse.length}), by reason:`);
    for (const [k, rs] of groupBy(knownRefuse, (r) => r.known!)) console.log(`  ${pad(rs.length, 5)}${k}`);
  }
}
if (falseRefuse.length) {
  console.log(`\nFALSE-REFUSE (${falseRefuse.length}), by first error:`);
  for (const [k, rs] of groupBy(falseRefuse, (r) => `${OVERLAP_RE.test(r.err ?? "") ? "overlap rule" : "another rule"}: ${strip(r.err ?? "")}`)) {
    console.log(`  ${pad(rs.length, 5)}${k}`);
    for (const r of rs.slice(0, 4)) console.log(`         e.g. ${r.id}`);
  }
}
// Expected refusals by another rule: say whether that rule is what refused them.
const banned = results.filter((r) => r.ban && r.got === "refuse" && !OVERLAP_RE.test(r.err ?? ""));
if (banned.length) console.log(`\nrefused by another rule as expected (${banned.map((b) => b.ban).filter((v, i, a) => a.indexOf(v) === i).join(", ")}): ${banned.length}`);

// Carrier family: one row per carrier and path. A refusal the oracle expects but whose first error is
// not the overlap rule is a MATCH counted apart (OTHER): some blanket rule hides whether the path
// itself is checked.
const cres = results.filter((r) => r.family === "carrier");
if (cres.length || cinvalid.some((r) => r.family === "carrier")) {
  const ccls = (r: Res) => (r.got === r.expect ? (r.got === "refuse" && !OVERLAP_RE.test(r.err ?? "") ? "OTHER" : "MATCH") : r.got === "accept" ? "FALSE-ACCEPT" : "FALSE-REFUSE");
  const where = (r: Res) => {
    const m = cmeta.get(r.id)!;
    return r.line === undefined ? "in a library header" : r.line < m.where! ? "before the path" : r.line === m.where ? "at the path" : "after the path";
  };
  console.log("\ncarrier store paths read from libc++ (free functions are a fixed list):");
  for (const [c, n] of Object.entries(cpathCounts)) console.log(`  ${pad(c, 10)}${pad(`${n.stores} store members`, 18)}${pad(`${n.targets} element targets`, 20)}${pad(`${n.free} free functions`, 19)}${n.skipped} skipped (see carrier-paths.txt)`);
  for (const car of CARRIERS) {
    const rows = new Map<string, { rs: Res[]; inv: number }>();
    const row = (r: Res) => {
      const m = cmeta.get(r.id)!;
      if (m.carrier !== car.id) return undefined;
      if (!rows.has(m.path)) rows.set(m.path, { rs: [], inv: 0 });
      return rows.get(m.path)!;
    };
    for (const r of cres) row(r)?.rs.push(r);
    for (const r of cinvalid) { const w = r.family === "carrier" ? row(r) : undefined; if (w) w.inv++; }
    if (!rows.size) continue;
    console.log(`\n${pad(`carrier ${car.id}: path`, 44)}${pad("match", 7)}${pad("other", 7)}${pad("false-accept", 14)}${pad("false-refuse", 14)}invalid`);
    for (const [path, { rs, inv }] of [...rows].sort((a, b) => a[0].localeCompare(b[0]))) {
      const n = (c: string) => rs.filter((r) => ccls(r) === c).length;
      console.log(`  ${pad(path, 42)}${pad(n("MATCH"), 7)}${pad(n("OTHER"), 7)}${pad(n("FALSE-ACCEPT"), 14)}${pad(n("FALSE-REFUSE"), 14)}${inv}`);
    }
  }
  const other = cres.filter((r) => ccls(r) === "OTHER");
  if (other.length) {
    console.log(`\ncarrier OTHER (${other.length}): expected refusal, first error from another rule; by error and where:`);
    for (const [k, rs] of groupBy(other, (r) => `${where(r)}: ${strip(r.err ?? "")}`)) console.log(`  ${pad(rs.length, 5)}${k}\n         e.g. ${rs[0].id}`);
  }
  const cfr = cres.filter((r) => ccls(r) === "FALSE-REFUSE");
  if (cfr.length) {
    console.log(`\ncarrier FALSE-REFUSE (${cfr.length}), by first error and where:`);
    for (const [k, rs] of groupBy(cfr, (r) => `${OVERLAP_RE.test(r.err ?? "") ? "overlap rule" : "another rule"} ${where(r)}: ${strip(r.err ?? "")}`)) {
      const paths = [...new Set(rs.map((r) => `${cmeta.get(r.id)!.carrier}/${cmeta.get(r.id)!.path}`))];
      console.log(`  ${pad(rs.length, 5)}${k}\n         paths: ${paths.slice(0, 8).join(" ")}${paths.length > 8 ? ` (+${paths.length - 8})` : ""}`);
    }
  }
}

const libAccepts = mresults.filter((r) => r.cls === "LIB-ACCEPT");
if (mresults.length) {
  console.log(`\n${pad("model: algorithm", 34)}${pad("pairs", 7)}${pad("match", 7)}${pad("lib-accept", 12)}${pad("lib-refuse", 12)}invalid`);
  for (const a of [...MALGS.map((m) => m.id), "all"]) {
    const rs = a === "all" ? mresults : mresults.filter((r) => r.alg === a);
    if (!rs.length) continue;
    const n = (c: string) => rs.filter((r) => r.cls === c).length;
    console.log(`${pad(a, 34)}${pad(rs.length, 7)}${pad(n("MATCH"), 7)}${pad(n("LIB-ACCEPT"), 12)}${pad(n("LIB-REFUSE"), 12)}${n("INVALID")}`);
  }
  if (libAccepts.length) {
    console.log(`\nLIB-ACCEPT (${libAccepts.length}): library call accepted, checked model refused`);
    for (const r of libAccepts) console.log(`  ${pad(r.asan ?? "", 30)}${r.id}  [model: ${strip(r.model.err ?? "")}]`);
  }
  const lr = mresults.filter((r) => r.cls === "LIB-REFUSE");
  if (lr.length) {
    console.log(`\nLIB-REFUSE (${lr.length}): library call refused, checked model accepted; by first error:`);
    for (const [k, rs] of groupBy(lr, (r) => strip(r.lib.err ?? ""))) {
      console.log(`  ${pad(rs.length, 5)}${k}`);
      for (const r of rs.slice(0, 4)) console.log(`         e.g. ${r.id}`);
    }
  }
  // A model should refuse only for overlap or invalidation; anything else means the model needs a
  // rewrite, since its verdict is then about the model's own shape and not the library's aliasing.
  const odd = mresults.filter((r) => r.cls !== "INVALID" && r.cls !== "MATCH" && r.model.got === "refuse" && !MODEL_RE.test(r.model.err ?? ""));
  if (odd.length) {
    console.log(`\nmodels refused by another rule (${odd.length}):`);
    for (const [k, rs] of groupBy(odd, (r) => strip(r.model.err ?? ""))) console.log(`  ${pad(rs.length, 5)}${k}  e.g. ${rs[0].id}`);
  }
}
// Nested: false accepts as HOLE (ASan fires) or looser than the model; matches split by whether the
// refusal is the invalidation or overlap rule; false refusals by shape; the shapes the model leaves out.
const ndim = (r: { id: string; dim?: string }) => r.dim ?? nestedMeta.get(r.id)?.dim ?? "base";
const nres = results.filter((r) => r.family === "nested" && ndim(r) === "base");
const nmBase = nmResults.filter((r) => ndim(r) === "base");
if (nres.length || nmBase.length) {
  const ninv = cinvalid.filter((r) => r.family === "nested" && ndim(r) === "base").length;
  const okRefuse = nres.filter((r) => r.expect === "refuse" && r.got === "refuse");
  const rightRule = okRefuse.filter((r) => MODEL_RE.test(r.err ?? "")).length;
  console.log(`\nnested: ${nres.length + ninv} modeled programs, ${ninv} plain C++ rejects (INVALID, left out), ${nres.length} judged`);
  console.log(`  expected accept ${nres.filter((r) => r.expect === "accept").length}, expected refuse ${nres.filter((r) => r.expect === "refuse").length}; matching refusals: ${rightRule} by the invalidation or overlap rule, ${okRefuse.length - rightRule} by another rule first`);
  const nfa = nres.filter((r) => r.got === "accept" && r.expect === "refuse");
  if (nfa.length) {
    console.log(`nested FALSE-ACCEPT (${nfa.length}):`);
    for (const r of nfa) console.log(`  ${pad(r.asan?.startsWith("ASan") ? `HOLE ${r.asan}` : `looser than model (${r.asan})`, 40)}${r.id}  [${r.why}]`);
  }
  const nfr = nres.filter((r) => r.got === "refuse" && r.expect === "accept");
  if (nfr.length) {
    console.log(`nested FALSE-REFUSE (${nfr.length}), by first error, with the shapes it hits:`);
    for (const [k, rs] of groupBy(nfr, (r) => `${OVERLAP_RE.test(r.err ?? "") ? "invalidation or overlap rule" : "another rule"}: ${strip(r.err ?? "")}`)) {
      const shapes = groupBy(rs, (r) => `${nestedShape.get(r.id)} ${r.id.split("/").slice(-2).join("/")}`);
      console.log(`  ${pad(rs.length, 5)}${k}`);
      for (const [s, xs] of shapes.slice(0, 4)) console.log(`         ${pad(xs.length, 4)}${s}  e.g. ${xs[0].id}`);
      if (shapes.length > 4) console.log(`         (+${shapes.length - 4} more shapes)`);
    }
  }
  if (nmBase.length) {
    console.log(`\nnested not modeled (${nmBase.length}), by reason: invalid / refused / accepted (ASan clean) / accepted with an ASan error`);
    for (const [k, rs] of groupBy(nmBase, (r) => r.nm!)) {
      const n = (f: (r: NmRes) => boolean) => rs.filter(f).length;
      console.log(`  ${pad(k, 50)}${n((r) => r.got === "invalid")} / ${n((r) => r.got === "refuse")} / ${n((r) => r.got === "accept" && !r.asan?.startsWith("ASan"))} / ${n((r) => !!r.asan?.startsWith("ASan"))}`);
    }
    for (const r of nmHoles.filter((r) => ndim(r) === "base")) console.log(`  HOLE ${pad(r.asan!, 34)}${r.id}`);
  }
  writeFileSync(join(OUT, "nested-not-modeled.json"), JSON.stringify(nmResults.map(({ src, ...r }) => r), null, 1));
}
// Nested dimensions (nested.ts, Dimensions): one block each.
const verdictOf = new Map<string, string>([...results.map((r) => [r.id, r.got] as [string, string]), ...cinvalid.map((r) => [r.id, "invalid"] as [string, string])]);
for (const dim of ["template", "returned", "loop", "ranges"]) {
  const rs = results.filter((r) => r.family === "nested" && ndim(r) === dim);
  const inv = cinvalid.filter((r) => r.family === "nested" && ndim(r) === dim);
  const nm = nmResults.filter((r) => ndim(r) === dim);
  if (!rs.length && !inv.length && !nm.length) continue;
  const [gen, kept] = nestedSampled[dim] ?? [rs.length + inv.length, rs.length + inv.length];
  const fa = rs.filter((r) => r.got === "accept" && r.expect === "refuse");
  const fr = rs.filter((r) => r.got === "refuse" && r.expect === "accept");
  const acc = rs.filter((r) => r.got === "accept" && r.expect === "accept");
  console.log(`\nnested-${dim}: ${gen + nm.length} generated${kept < gen ? ` (${kept} of ${gen} modeled kept, 1 in ${NESTED_SAMPLE} by id hash)` : ""}; modeled: ${inv.length} invalid, ${rs.length} judged, ${rs.filter((r) => r.got === r.expect).length} match, ${fa.length} false accept (${fa.filter((r) => r.asan?.startsWith("ASan")).length} ASan-confirmed), ${fr.length} false refuse; accepted by both run under ASan: ${acc.length}, memory errors ${acc.filter((r) => r.asan?.startsWith("ASan")).length}`);
  for (const r of fa) console.log(`  FALSE-ACCEPT ${pad(r.asan?.startsWith("ASan") ? `HOLE ${r.asan}` : `looser than model (${r.asan})`, 36)}${r.id}  [${r.why}]`);
  for (const r of acc.filter((r) => r.asan?.startsWith("ASan"))) console.log(`  HOLE (model and compiler both accept) ${pad(r.asan!, 30)}${r.id}`);
  if (fr.length) {
    console.log(`  false refusals by first error, with shapes:`);
    for (const [k, xs] of groupBy(fr, (r) => `${OVERLAP_RE.test(r.err ?? "") ? "invalidation or overlap rule" : "another rule"}: ${strip(r.err ?? "")}`).slice(0, 8)) {
      console.log(`    ${pad(xs.length, 5)}${k}`);
      for (const [sh, ys] of groupBy(xs, (r) => nestedShape.get(r.id)!).slice(0, 4)) console.log(`           ${pad(ys.length, 4)}${sh}  e.g. ${ys[0].id}`);
    }
  }
  if (dim === "template") {
    // The same program without the template: any different compiler verdict is a finding.
    const diff = rs.filter((r) => {
      const bs = nestedMeta.get(r.id)?.base ?? [];
      const bv = bs.map((b) => verdictOf.get(b));
      if (bv.some((v) => v === undefined || v === "invalid")) return false;
      return r.got !== (bv.includes("refuse") ? "refuse" : "accept");
    });
    console.log(`  compiler verdict differs from the program without the template: ${diff.length} (template accepts, base refuses: ${diff.filter((r) => r.got === "accept").length})`);
    for (const [k, xs] of groupBy(diff, (r) => `${nestedShape.get(r.id)} ${r.got === "accept" ? "accepts" : `refuses: ${strip(r.err ?? "")}`}`).slice(0, 12)) console.log(`    ${pad(xs.length, 5)}${k}  e.g. ${xs[0].id}`);
  }
  if (nm.length) {
    console.log(`  not modeled, by reason: invalid / refused / accepted (ASan clean) / accepted with an ASan error`);
    for (const [k, xs] of groupBy(nm, (r) => r.shape)) {
      const n = (f: (r: NmRes) => boolean) => xs.filter(f).length;
      console.log(`    ${pad(k, 30)}${n((r) => r.got === "invalid")} / ${n((r) => r.got === "refuse")} / ${n((r) => r.got === "accept" && !r.asan?.startsWith("ASan"))} / ${n((r) => !!r.asan?.startsWith("ASan"))}`);
    }
    for (const r of nm.filter((r) => r.asan?.startsWith("ASan"))) console.log(`    HOLE ${pad(r.asan!, 34)}${r.id}`);
  }
}
// families.ts: per family, ASan runs and holes, invalid programs, and false refusals by first error.
const finvalid = cinvalid.filter((r) => famNames.includes(r.family));
for (const fam of famNames) {
  const rs = results.filter((r) => r.family === fam);
  if (!rs.length && !finvalid.some((r) => r.family === fam)) continue;
  const acc = famAccepts.filter((r) => r.family === fam);
  const asanErr = acc.filter((r) => r.asan?.startsWith("ASan"));
  const [ah, an] = famAudit.get(fam) ?? [0, 0];
  console.log(`\n${fam}: damaging bodies crash ${ah} of ${an} sampled programs the oracle refuses${an && !ah ? " (AUDIT FAILS: the ASan runs below prove nothing)" : ""}`);
  console.log(`${fam}: ${rs.length} judged, ${finvalid.filter((r) => r.family === fam).length} invalid; accepted with a damaging body run under ASan: ${acc.length}, memory errors ${asanErr.length} (HOLE, bodies accepted too: ${asanErr.filter((r) => r.full?.got === "accept").length})`);
  for (const r of asanErr) console.log(`  ${r.full?.got === "accept" ? "HOLE" : "callee refuses"} ${pad(r.asan!, 30)}${r.id}  [expected ${r.expect}: ${r.why}]${r.full?.got === "refuse" ? ` callee: ${strip(r.full.err ?? "")}` : ""}`);
  for (const r of finvalid.filter((r) => r.family === fam).slice(0, 5)) console.log(`  INVALID ${r.id}: ${r.err}`);
  const fr = rs.filter((r) => r.got === "refuse" && r.expect === "accept");
  if (fr.length) {
    console.log(`  FALSE-REFUSE (${fr.length}), by first error:`);
    for (const [k, xs] of groupBy(fr, (r) => `${OVERLAP_RE.test(r.err ?? "") ? "overlap rule" : "another rule"}: ${strip(r.err ?? "")}`)) {
      console.log(`    ${pad(xs.length, 5)}${k}`);
      for (const x of xs.slice(0, 3)) console.log(`           e.g. ${x.id}`);
    }
  }
}
writeFileSync(join(OUT, "results.json"), JSON.stringify(results.map(({ src, ...r }) => r), null, 1));
writeFileSync(join(OUT, "model-results.json"), JSON.stringify(mresults.map(({ lib, model, ...r }) => ({ ...r, libErr: lib.err, modelErr: model.err })), null, 1));
console.log(`\nprograms, results.json and model-results.json in ${OUT}`);
if (ainvalid.length) {
  console.log(`\nalgoinputs programs that are not valid C++ (${ainvalid.length}):`);
  for (const r of ainvalid) console.log(`  ${r.id}`);
}
// libmembers lists every over-strict refusal it expects (LIBMEMBERS_KNOWN), so any other one is a
// regression of a member the checker used to accept.
const lmRefuse = falseRefuse.filter((r) => r.family === "libmembers");
if (nestedAccepts.length) {
  console.log(`\nnested accepted by both the model and the compiler, run under ASan: ${nestedAccepts.length}, memory errors: ${modelMisses.length}`);
  for (const r of modelMisses) console.log(`  HOLE (model and compiler both accept) ${pad(r.asan!, 34)}${r.id}`);
}
// A false accept in a nested dimension other than base fails only when ASan confirms it; the rest are
// listed (looser than the model, or a verdict that differs from the program without the wrapper).
const failingAccepts = falseAccepts.filter((r) => r.family !== "nested" || (nestedMeta.get(r.id)?.dim ?? "base") === "base" || r.asan?.startsWith("ASan"));
if (CHECK && (failingAccepts.length || libAccepts.length || ainvalid.length || lmRefuse.length || nmHoles.length || modelMisses.length || famHoles.length || finvalid.length || deadAudit.length)) process.exit(1);
