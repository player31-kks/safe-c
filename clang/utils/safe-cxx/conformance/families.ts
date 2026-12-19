// Call-site families beyond the carrier ones in gen.ts: implicit `this` (thisarg), callees that are not
// named (indirect), rule 5's iterator-range exemption (itrange), borrows chosen by control flow
// (branch), parameter packs (pack), operators of a class given the object itself (selfop), and borrows
// across a throw (except). The expected verdict is callOk from Defs.lean (as transcribed in gen.ts) on
// the arguments the call actually has, or a stated rule where the model has none (itrange, except).
// See README.md.
//
// Every program has a damaging callee body under -DBODY (free what one argument owns, then read
// through the other). gen.ts runs every accepted program whose body damages under ASan, and checks the
// same program with its bodies under -fsafe-cxx: an ASan error in a program accepted both ways is a HOLE.

export type FProg = {
  id: string;
  family: string;
  src: string;
  expect: "accept" | "refuse";
  why: string;
  ban?: string;
  damages: boolean; // the -DBODY build writes through one argument while another is in use
};

// Fail closed: a generator that stops producing must not pass. About two thirds of what each makes.
export const FAMILY_FLOORS: Record<string, number> = { thisarg: 700, indirect: 400, itrange: 500, branch: 160, pack: 250, selfop: 250, except: 60 };

export const FAM_INCLUDES = ["algorithm", "functional", "iterator", "memory", "optional", "span", "string", "string_view", "tuple", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
const HEAD = `${FAM_INCLUDES}using S = std::string;
using V = std::vector<std::string>;
// 100 characters, past the short-string buffer, so freeing a string frees heap memory.
inline V mkv() { return V(4, S(100, 'x')); }
`;
const MAIN = `#ifdef BODY\nint main() { return test() == 7; }\n#endif\n`;
// A body only in the ASan build; the checked build sees `return 0;` (lambdas cannot be declared apart).
const B = (body: string) => `\n#ifdef BODY\n  ${body}\n#else\n  return 0;\n#endif\n`;
// A named function: declared in the checked build, defined in the ASan build (as gen.ts does).
const fn = (sig: string, body: string) => `#ifdef BODY\n${sig} { ${body} }\n#else\n${sig};\n#endif\n`;

type Arg = { mut: boolean; loans: string[] };
function callOk(args: Arg[]) {
  for (let i = 0; i < args.length; i++)
    for (let j = i + 1; j < args.length; j++) {
      const a = args[i], b = args[j];
      if ((a.mut || b.mut) && a.loans.some((l) => b.loans.includes(l))) return false;
    }
  return true;
}

// Parameter kinds by the type of the value passed: a string (S), the vector (V) or the class (K).
// `keep` takes a borrow into what the parameter reaches, `write` frees what it owns, `read` uses it.
type PK = { id: string; ty: (k: string) => string; mut: boolean; byval?: boolean; keep: (a: string) => string; write?: (a: string) => string; read: (a: string) => string };
const SK: PK[] = [
  { id: "cref", ty: () => "const S&", mut: false, keep: (a) => `std::string_view k = ${a};`, read: (a) => `int(${a}.size())` },
  { id: "ref", ty: () => "S&", mut: true, keep: (a) => `std::string_view k = ${a};`, write: (a) => `${a} = S(); ${a}.shrink_to_fit();`, read: (a) => `int(${a}.size())` },
  { id: "val", ty: () => "S", mut: false, byval: true, keep: (a) => `std::string_view k = ${a};`, read: (a) => `int(${a}.size())` },
  { id: "sv", ty: () => "std::string_view", mut: false, keep: (a) => `std::string_view k = ${a};`, read: (a) => `int(${a}[0])` },
];
const VK: PK[] = [
  { id: "cref", ty: () => "const V&", mut: false, keep: (a) => `std::string_view k = ${a}[0];`, read: (a) => `int(${a}.size()) + (${a}.empty() ? 0 : int(${a}[0].size()))` },
  { id: "ref", ty: () => "V&", mut: true, keep: (a) => `std::string_view k = ${a}[0];`, write: (a) => `${a}.clear(); ${a}.shrink_to_fit();`, read: (a) => `int(${a}.size())` },
  { id: "val", ty: () => "V", mut: false, byval: true, keep: (a) => `std::string_view k = ${a}[0];`, read: (a) => `int(${a}.size())` },
  { id: "span", ty: () => "std::span<S>", mut: true, keep: (a) => `std::string_view k = ${a}[0];`, write: (a) => `${a}[0] = S(); ${a}[0].shrink_to_fit();`, read: (a) => `int(${a}[0].size())` },
  { id: "cspan", ty: () => "std::span<const S>", mut: false, keep: (a) => `std::string_view k = ${a}[0];`, read: (a) => `int(${a}[0].size())` },
];
const KK: PK[] = [
  { id: "cref", ty: (k) => `const ${k}&`, mut: false, keep: (a) => `std::string_view k = ${a}.items[0];`, read: (a) => `int(${a}.items.size()) + (${a}.items.empty() ? 0 : int(${a}.items[0].size()))` },
  { id: "ref", ty: (k) => `${k}&`, mut: true, keep: (a) => `std::string_view k = ${a}.items[0];`, write: (a) => `${a}.items.clear(); ${a}.items.shrink_to_fit(); ${a}.kids.clear(); ${a}.kids.shrink_to_fit();`, read: (a) => `int(${a}.items.size())` },
  { id: "val", ty: (k) => k, mut: false, byval: true, keep: (a) => `std::string_view k = ${a}.items[0];`, read: (a) => `int(${a}.items.size())` },
];
const KINDS: Record<"S" | "V" | "K", PK[]> = { S: SK, V: VK, K: KK };
const argOf = (p: PK, rel: boolean): Arg => ({ mut: p.mut, loans: p.byval ? [] : [rel ? "v" : "w"] });

// =============================================================================================
// thisarg: the implicit object argument of a user member function against its explicit argument.
type Src = { id: string; ty: "S" | "V" | "K"; e: (pre: string, self: string) => string; rel: boolean; constOnly?: boolean; only?: string[] };
const THIS_SRCS: Src[] = [
  { id: "self", ty: "K", e: (_p, s) => s, rel: true },
  { id: "field", ty: "V", e: (p) => `${p}items`, rel: true },
  { id: "elem", ty: "S", e: (p) => `${p}items[0]`, rel: true },
  { id: "kid", ty: "K", e: (p) => `${p}kids[0]`, rel: true },
  { id: "kid-elem", ty: "S", e: (p) => `${p}kids[0].items[0]`, rel: true },
  { id: "getter", ty: "S", e: (p) => `${p}first()`, rel: true, constOnly: true },
  { id: "view-getter", ty: "V", e: (p) => `${p}view()`, rel: true, only: ["cspan"] },
  { id: "copy", ty: "S", e: (p) => `S(${p}items[0])`, rel: false, constOnly: true },
  { id: "other-elem", ty: "S", e: () => "u.items[0]", rel: false },
  { id: "other", ty: "K", e: () => "u", rel: false },
];
// How the call reaches the object: the object expression, the prefix of its members in the argument, the
// object itself, and declarations before the call.
const THIS_REACH: { id: string; call: (m: string, a: string) => string; pre: string; self: string; decl: string; inner?: boolean }[] = [
  { id: "dot", call: (m, a) => `t.${m}(${a})`, pre: "t.", self: "t", decl: "" },
  { id: "alias-ref", call: (m, a) => `r.${m}(${a})`, pre: "t.", self: "t", decl: "T& r = t;" },
  { id: "unique_ptr", call: (m, a) => `p->${m}(${a})`, pre: "p->", self: "*p", decl: "std::unique_ptr<T> p = std::make_unique<T>(); fill(*p);" },
  { id: "vector-elem", call: (m, a) => `ts[0].${m}(${a})`, pre: "ts[0].", self: "ts[0]", decl: "std::vector<T> ts(2); fill(ts[0]); fill(ts[1]);" },
  { id: "implicit-this", call: (m, a) => `${m}(${a})`, pre: "", self: "*this", decl: "", inner: true },
  { id: "explicit-this", call: (m, a) => `this->${m}(${a})`, pre: "this->", self: "*this", decl: "", inner: true },
];
type CKind = "plain" | "template" | "derived";
function thisargPrograms(out: FProg[]) {
  for (const ck of ["plain", "template", "derived"] as CKind[])
    for (const form of ["method", "static"] as const)
      for (const mconst of [false, true])
        for (const reach of THIS_REACH) {
          if (form === "static" && reach.inner) continue;
          for (const src of THIS_SRCS)
            for (const pk of KINDS[src.ty]) {
              if (src.constOnly && pk.mut) continue;
              if (src.only && !src.only.includes(pk.id)) continue;
              // A by-value class argument of the derived class slices; still a copy.
              out.push(thisargProg(ck, form, mconst, reach, src, pk));
            }
        }
}
function thisargProg(ck: CKind, form: "method" | "static", mconst: boolean, reach: (typeof THIS_REACH)[number], src: Src, pk: PK): FProg {
  // K is the type of kids[0] (and the parameter type for class arguments); T the object's class.
  // Inside the class template its injected name; T (the alias) is declared after it.
  const K = ck === "derived" ? "Bs" : ck === "template" ? "TT" : "T";
  const KF = ck === "template" ? "T" : K;
  const ptype = pk.ty(K);
  const sp = form === "static" ? "self." : "this->";
  const thisMut = !mconst;
  // Callee body: the object writable -> free what it owns, read the argument; else the argument
  // writable -> keep a borrow into the object at two depths, free through the argument, read.
  let body: string, damages = true;
  if (thisMut) body = `${sp}items.clear(); ${sp}items.shrink_to_fit(); ${sp}kids.clear(); ${sp}kids.shrink_to_fit(); return ${pk.read("a")};`;
  else if (pk.mut) body = `std::string_view k1 = ${sp}items[0]; std::string_view k2 = ${sp}kids[0].items[0]; ${pk.write!("a")} return int(k1[0]) + int(k2[0]);`;
  else { body = `return ${pk.read("a")} + int(${sp}items.size());`; damages = false; }
  const q = mconst ? " const" : "";
  const selfTy = mconst ? `const ${K}&` : `${K}&`;
  const mdecl = form === "static" ? `static int m(${selfTy} self, ${ptype} a);` : `int m(${ptype} a)${q};`;
  const members = (cls: string) =>
    `  V items;\n  std::vector<${cls}> kids;\n  const S& first() const { return items[0]; }\n  std::span<const S> view() const { return items; }\n  ${mdecl}\n`;
  const tmplPre = ck === "template" ? "template <class X> " : "";
  const qual = ck === "template" ? "TT<X>::" : ck === "derived" ? "Bs::" : "T::";
  const mdef = form === "static" ? `${tmplPre}int ${qual}m(${selfTy} self, ${ptype} a)` : `${tmplPre}int ${qual}m(${ptype} a)${q}`;
  const viaDecl = "  int via(T& u);\n";
  let cls: string;
  if (ck === "plain") cls = `struct T {\n${members("T")}${viaDecl}};\n`;
  else if (ck === "template") cls = `template <class X> struct TT {\n${members("TT")}  int via(TT& u);\n};\nusing T = TT<S>;\n`;
  else cls = `struct Bs {\n${members("Bs")}};\nstruct T : Bs {\n${viaDecl}};\n`;
  const arg = src.e(reach.pre, reach.self);
  const callee = form === "static" ? (reach.inner ? "" : `T::m`) : "m";
  const call = form === "static" ? `T::m(${reach.self}, ${arg})` : reach.call(callee, arg);
  const viaDef = ck === "template" ? `template <class X> int TT<X>::via(TT& u)` : "int T::via(T& u)";
  const fill = `void fill(${KF}& k) { k.items = mkv(); k.kids.resize(2); for (${KF}& c : k.kids) c.items = mkv(); }\n`;
  const src2 =
    HEAD + cls + fill +
    `#ifdef BODY\n${mdef} { ${body} }\n#endif\n` +
    `${viaDef} { (void)u; return ${reach.inner ? call : "0"}; }\n` +
    `int test() {\n  T t; fill(t);\n  T u; fill(u);\n  ${reach.decl}\n  return ${reach.inner ? "t.via(u)" : call};\n}\n` + MAIN;
  const ok = callOk([{ mut: thisMut, loans: ["v"] }, argOf(pk, src.rel)]);
  return {
    id: `thisarg/${ck}/${form}${mconst ? "-const" : ""}/${reach.id}/${src.id}/${pk.id}`,
    family: "thisarg",
    src: src2,
    expect: ok ? "accept" : "refuse",
    why: ok ? "callOk" : "callOk: the object or the argument is writable and they overlap",
    damages,
  };
}

// =============================================================================================
// Shared by indirect and pack: a callee g(P1 a, P2 b), P1 over the vector, P2 over a string or the vector,
// given data that overlaps (v and v[0], or v twice) or not (w).
type Pair = { p1: PK; p2: PK; p2ty: "S" | "V" };
const PAIRS: Pair[] = [];
for (const p1 of VK.filter((k) => !k.byval)) for (const p2ty of ["S", "V"] as const) for (const p2 of KINDS[p2ty].filter((k) => !k.byval)) PAIRS.push({ p1, p2, p2ty });
const gBody = (pr: Pair): [string, boolean] => {
  if (pr.p1.mut) return [`${pr.p2.keep("b")} ${pr.p1.write!("a")} return int(k[0]);`, true];
  if (pr.p2.mut) return [`${pr.p1.keep("a")} ${pr.p2.write!("b")} return int(k[0]);`, true];
  return [`return ${pr.p1.read("a")} + ${pr.p2.read("b")};`, false];
};
// The first argument is always v; the second is v (or v[0]) when they overlap, w (or w[0]) when not.
const pairArgs = (pr: Pair, rel: boolean): [string, string] => ["v", pr.p2ty === "S" ? `${rel ? "v" : "w"}[0]` : rel ? "v" : "w"];
const pairOk = (pr: Pair, rel: boolean) => callOk([argOf(pr.p1, true), argOf(pr.p2, rel)]);
const pid = (pr: Pair) => `${pr.p1.id}(V),${pr.p2.id}(${pr.p2ty})`;

// =============================================================================================
// indirect: the callee is not named at the call.
type IForm = { id: string; pre: (sig: string, ty: string, body: string) => string; call: (a: string, b: string) => string; ban?: string };
const IFORMS: IForm[] = [
  { id: "direct", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `g(${a}, ${b})` },
  { id: "fn-pointer", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `fp(${a}, ${b})`, ban: "call-through-function-pointer" },
  { id: "fn-pointer-typed", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `fq(${a}, ${b})`, ban: "call-through-function-pointer" },
  { id: "fn-reference", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `fr(${a}, ${b})` },
  { id: "lambda", pre: () => "", call: (a, b) => `l(${a}, ${b})` },
  { id: "generic-lambda", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `gl(${a}, ${b})` },
  { id: "functor", pre: (sig, _t, body) => `struct F { int operator()${sig} const; };\n#ifdef BODY\nint F::operator()${sig} const { ${body} }\n#endif\n`, call: (a, b) => `F{}(${a}, ${b})` },
  { id: "virtual-base-ref", pre: (sig, _t, body) => `struct Bv { virtual ~Bv() = default; virtual int vm${sig} = 0; };\nstruct Dv final : Bv { int vm${sig} override; };\n#ifdef BODY\nint Dv::vm${sig} { ${body} }\n#endif\n`, call: (a, b) => `bv.vm(${a}, ${b})` },
  { id: "virtual-derived", pre: (sig, _t, body) => `struct Bv { virtual ~Bv() = default; virtual int vm${sig} = 0; };\nstruct Dv final : Bv { int vm${sig} override; };\n#ifdef BODY\nint Dv::vm${sig} { ${body} }\n#endif\n`, call: (a, b) => `dv.vm(${a}, ${b})` },
  { id: "member-fn-pointer", pre: (sig, _t, body) => `struct H { int m${sig}; };\n#ifdef BODY\nint H::m${sig} { ${body} }\n#endif\n`, call: (a, b) => `(h.*pm)(${a}, ${b})`, ban: "member-function-pointer" },
  { id: "std::function(fn)", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `sf(${a}, ${b})` },
  { id: "std::function(lambda)", pre: () => "", call: (a, b) => `sfl(${a}, ${b})` },
  { id: "std::invoke", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `std::invoke(g, ${a}, ${b})`, ban: "not-on-library-list" },
  { id: "template-param(fn)", pre: (sig, _t, body) => fn(`int g${sig}`, body), call: (a, b) => `callF(g, ${a}, ${b})`, ban: "call-through-function-pointer" },
  { id: "template-param(lambda)", pre: () => "", call: (a, b) => `callF(l, ${a}, ${b})` },
];
function indirectPrograms(out: FProg[]) {
  for (const f of IFORMS)
    for (const pr of PAIRS)
      for (const rel of [true, false]) {
        const sig = `(${pr.p1.ty("")} a, ${pr.p2.ty("")} b)`;
        const fty = `int(${pr.p1.ty("")}, ${pr.p2.ty("")})`;
        const [body, damages] = gBody(pr);
        const lam = `[]${sig} -> int {${B(body)}}`;
        let decl = "";
        if (f.id === "fn-pointer") decl = "auto fp = g;";
        else if (f.id === "fn-pointer-typed") decl = `int (*fq)(${pr.p1.ty("")}, ${pr.p2.ty("")}) = g;`;
        else if (f.id === "fn-reference") decl = `int (&fr)(${pr.p1.ty("")}, ${pr.p2.ty("")}) = g;`;
        else if (f.id === "lambda" || f.id === "template-param(lambda)") decl = `auto l = ${lam};`;
        else if (f.id === "generic-lambda") decl = "auto gl = [](auto&& x, auto&& y) -> int { return g(x, y); };";
        else if (f.id.startsWith("virtual")) decl = f.id === "virtual-base-ref" ? "Dv dv; Bv& bv = dv;" : "Dv dv;";
        else if (f.id === "member-fn-pointer") decl = "H h; auto pm = &H::m;";
        else if (f.id === "std::function(fn)") decl = `std::function<${fty}> sf = g;`;
        else if (f.id === "std::function(lambda)") decl = `std::function<${fty}> sfl = ${lam};`;
        const tparam = f.id.startsWith("template-param") ? `template <class Fn> int callF(Fn f, ${pr.p1.ty("")} a, ${pr.p2.ty("")} b) { return f(a, b); }\n` : "";
        const [a, b] = pairArgs(pr, rel);
        const src = HEAD + f.pre(sig, fty, body) + tparam +
          `int test() {\n  V v = mkv();\n  V w = mkv();\n  ${decl}\n  return ${f.call(a, b)};\n}\n` + MAIN;
        // auto&& given the non-const lvalues v and v[0] deduces V& and S&: the lambda's own call has two
        // writable arguments, whatever g takes.
        const ok = f.id === "generic-lambda" ? callOk([{ mut: true, loans: ["v"] }, { mut: true, loans: [rel ? "v" : "w"] }]) : pairOk(pr, rel);
        out.push({
          id: `indirect/${f.id}/${pid(pr)}/${rel ? "overlap" : "disjoint"}`,
          family: "indirect",
          src,
          expect: ok && !f.ban ? "accept" : "refuse",
          why: ok ? (f.ban ? `banned:${f.ban}` : "callOk") : "callOk: a writable argument overlaps the other",
          ban: f.ban,
          damages,
        });
      }
}

// =============================================================================================
// itrange: rule 5 exempts iterators of one range from each other. Stated rule (the model has none):
// iterator arguments of one container type (iterator and const_iterator) form one range, which must
// come from one container (else refused: "range-ends-from-two-containers"); the range against every
// other argument is callOk, the range writable iff one of its iterators is. reverse_iterator is its own
// type. Every accepted program whose body damages is run under ASan.
type ItP = { id: string; params: string; mut: boolean; group: "it" | "rit" | null; keep: string; write?: string; read: string; srcs: { id: string; e: string; loans: string[] }[] };
const IT_SECOND: ItP[] = [
  { id: "none", params: "", mut: false, group: null, keep: "", read: "0", srcs: [{ id: "-", e: "", loans: [] }] },
  ...SK.map((k): ItP => ({
    id: `str-${k.id}`, params: `, ${k.ty("")} x`, mut: k.mut, group: null, keep: k.keep("x"), write: k.write?.("x"), read: k.read("x"),
    srcs: [{ id: "v[0]", e: "v[0]", loans: k.byval ? [] : ["v"] }, { id: "v[1]", e: "v[1]", loans: k.byval ? [] : ["v"] }, { id: "w[0]", e: "w[0]", loans: k.byval ? [] : ["w"] }],
  })),
  ...VK.map((k): ItP => ({
    id: `vec-${k.id}`, params: `, ${k.ty("")} x`, mut: k.mut, group: null, keep: k.keep("x"), write: k.write?.("x"), read: k.read("x"),
    srcs: [{ id: "v", e: "v", loans: k.byval ? [] : ["v"] }, { id: "w", e: "w", loans: k.byval ? [] : ["w"] }],
  })),
  { id: "it-pair", params: ", It b2, It e2", mut: true, group: "it", keep: "std::string_view k = *b2;", write: "for (It i = b2; i != e2; ++i) { *i = S(); i->shrink_to_fit(); }", read: "int(b2->size())",
    srcs: [{ id: "same", e: "v.begin(), v.end()", loans: ["v"] }, { id: "tail", e: "v.begin() + 1, v.end()", loans: ["v"] }, { id: "other", e: "w.begin(), w.end()", loans: ["w"] }] },
  { id: "cit-pair", params: ", CIt b2, CIt e2", mut: false, group: "it", keep: "std::string_view k = *b2;", read: "int(b2->size())",
    srcs: [{ id: "same", e: "v.cbegin(), v.cend()", loans: ["v"] }, { id: "tail", e: "v.cbegin() + 1, v.cend()", loans: ["v"] }, { id: "other", e: "w.cbegin(), w.cend()", loans: ["w"] }] },
  { id: "it-one", params: ", It m", mut: true, group: "it", keep: "std::string_view k = *m;", write: "*m = S(); m->shrink_to_fit();", read: "int(m->size())",
    srcs: [{ id: "v.begin()+1", e: "v.begin() + 1", loans: ["v"] }, { id: "w.begin()", e: "w.begin()", loans: ["w"] }] },
  { id: "rit-pair", params: ", RIt b2, RIt e2", mut: true, group: "rit", keep: "std::string_view k = *b2;", write: "for (RIt i = b2; i != e2; ++i) { *i = S(); i->shrink_to_fit(); }", read: "int(b2->size())",
    srcs: [{ id: "same", e: "v.rbegin(), v.rend()", loans: ["v"] }, { id: "other", e: "w.rbegin(), w.rend()", loans: ["w"] }] },
];
const IT_FIRST: { id: string; ty: string; mut: boolean; srcs: { id: string; e: string; two?: boolean }[] }[] = [
  { id: "It", ty: "It", mut: true, srcs: [{ id: "full", e: "v.begin(), v.end()" }, { id: "head", e: "v.begin(), v.begin() + 2" }, { id: "tail", e: "v.begin() + 1, v.end()" }, { id: "two-containers", e: "v.begin(), w.end()", two: true }] },
  { id: "CIt", ty: "CIt", mut: false, srcs: [{ id: "full", e: "v.cbegin(), v.cend()" }, { id: "tail", e: "v.cbegin() + 1, v.cend()" }] },
];
function itrangePrograms(out: FProg[]) {
  for (const callee of ["concrete", "template", "generic-lambda"] as const)
    for (const f1 of IT_FIRST)
      for (const sec of IT_SECOND)
        for (const s1 of f1.srcs)
          for (const s2 of sec.srcs) {
            if (s1.two && sec.id !== "none" && sec.id !== "str-cref") continue;
            // The first range's body: writable -> keep through the other argument, free the range, read;
            // the other writable -> keep through the range, free through it, read.
            let body: string, damages = true;
            const freeRange = `for (${callee === "concrete" ? f1.ty : "auto"} i = b; i != e; ++i) { *i = S(); i->shrink_to_fit(); }`;
            if (f1.mut && sec.keep) body = `if (b == e) return 0; ${sec.keep} ${freeRange} return int(k[0]);`;
            else if (sec.mut && sec.write) body = `if (b == e) return 0; std::string_view k = *b; ${sec.write} return int(k[0]);`;
            else if (f1.mut && sec.id === "none") { body = `if (b == e) return 0; ${freeRange} return 0;`; damages = false; }
            else { body = `if (b == e) return 0; return int(b->size()) + ${sec.read};`; damages = false; }
            const ps = `(${f1.ty} b, ${f1.ty} e${sec.params})`;
            let pre: string, call: string;
            const args = `${s1.e}${s2.e ? ", " + s2.e : ""}`;
            if (callee === "concrete") { pre = fn(`int r${ps}`, body); call = `r(${args})`; }
            else if (callee === "template") { pre = `template <class I> int r(I b, I e${sec.params}) {${B(body)}}\n`; call = `r(${args})`; }
            else {
              const gp = `(auto b, auto e${sec.params.replace(/, (It|CIt|RIt) (\w+)/g, ", auto $2")})`;
              pre = ""; call = `[]${gp} -> int {${B(body)}}(${args})`;
            }
            const src = `${HEAD}using It = V::iterator;\nusing CIt = V::const_iterator;\nusing RIt = V::reverse_iterator;\n${pre}` +
              `int test() {\n  V v = mkv();\n  V w = mkv();\n  return ${call};\n}\n` + MAIN;
            // The oracle: group iterator arguments into ranges, then callOk across ranges and the rest.
            const twoContainers = !!s1.two || (sec.group === "it" && s2.loans[0] !== "v");
            let ok: boolean, ban: string | undefined;
            if (twoContainers) { ok = false; ban = "range-ends-from-two-containers"; }
            else if (sec.group === "it") ok = true;
            else ok = callOk([{ mut: f1.mut, loans: ["v"] }, { mut: sec.mut, loans: s2.loans }]);
            out.push({
              id: `itrange/${callee}/${f1.id}-${s1.id}/${sec.id}-${s2.id}`,
              family: "itrange",
              src,
              expect: ok ? "accept" : "refuse",
              why: ban ? `banned:${ban}` : ok ? (sec.group === "it" ? "rule 5: one range, exempt" : "callOk") : "callOk: the range or the other argument is writable and they overlap",
              ban,
              damages,
            });
          }
}

// =============================================================================================
// branch: which borrow is passed depends on control flow. Expected: callOk with the borrow's loans the
// join of every candidate that may reach the call.
type BCallee = { id: string; chosen: PK; other: PK; ref: boolean; cty: "S" | "V"; otherE: string };
const BCALLEES: BCallee[] = [
  { id: "cref(S)|ref(V)", chosen: SK[0], other: VK[1], ref: true, cty: "S", otherE: "v" },
  { id: "ref(S)|cref(V)", chosen: SK[1], other: VK[0], ref: true, cty: "S", otherE: "v" },
  { id: "sv|ref(V)", chosen: SK[3], other: VK[1], ref: false, cty: "S", otherE: "v" },
  { id: "span|span", chosen: VK[3], other: VK[3], ref: false, cty: "V", otherE: "std::span<S>(v)" },
  { id: "cspan|ref(V)", chosen: VK[4], other: VK[1], ref: false, cty: "V", otherE: "v" },
  { id: "span|cref(S)", chosen: VK[3], other: SK[0], ref: false, cty: "V", otherE: "v[0]" },
  { id: "ref(V)|cref(S)", chosen: VK[1], other: SK[0], ref: true, cty: "V", otherE: "v[0]" },
];
type BForm = { id: string; refOk: boolean; pre?: (ty: string) => string; stmt: (ty: string, c1: string, c2: string, call: (x: string) => string) => string; reach: "both" | "c2" | "c1" };
const BFORMS: BForm[] = [
  { id: "ternary", refOk: true, stmt: (ty, c1, c2, call) => `${ty} x = c ? ${c1} : ${c2};\n  return ${call("x")};`, reach: "both" },
  { id: "if-else", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  if (c) x = ${c1}; else x = ${c2};\n  return ${call("x")};`, reach: "both" },
  { id: "if-only", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  if (c) x = ${c1};\n  return ${call("x")};`, reach: "both" },
  { id: "switch", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  switch (n) { case 1: x = ${c1}; break; default: break; }\n  return ${call("x")};`, reach: "both" },
  { id: "helper-ternary", refOk: true, pre: (ty) => `${ty} pick(${ty} a, ${ty} b, bool c) { return c ? a : b; }\n`, stmt: (_ty, c1, c2, call) => `return ${call(`pick(${c1}, ${c2}, c)`)};`, reach: "both" },
  { id: "helper-if", refOk: true, pre: (ty) => `${ty} pick(${ty} a, ${ty} b, bool c) { if (c) return a; return b; }\n`, stmt: (_ty, c1, c2, call) => `return ${call(`pick(${c1}, ${c2}, c)`)};`, reach: "both" },
  { id: "lambda-pick", refOk: true, stmt: (ty, c1, c2, call) => `auto pick = [](${ty} a, ${ty} b, bool cc) -> ${ty} { return cc ? a : b; };\n  return ${call(`pick(${c1}, ${c2}, c)`)};`, reach: "both" },
  { id: "loop-rebind", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  for (int i = 0; i < n; i++) { if (i == 1) x = ${c1}; }\n  return ${call("x")};`, reach: "both" },
  { id: "loop-call-then-rebind", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  int s = 0;\n  for (int i = 0; i < n; i++) { s += ${call("x")}; x = ${c1}; }\n  return s;`, reach: "both" },
  { id: "while-rebind", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  int i = 0;\n  while (i++ < n) x = ${c1};\n  return ${call("x")};`, reach: "both" },
  { id: "rebind-before-call", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c1}};\n  x = ${c2};\n  return ${call("x")};`, reach: "c2" },
  { id: "early-return", refOk: false, stmt: (ty, c1, c2, call) => `${ty} x{${c2}};\n  if (c) { x = ${c1}; return 0; }\n  return ${call("x")};`, reach: "c2" },
];
function branchPrograms(out: FProg[]) {
  for (const bc of BCALLEES)
    for (const f of BFORMS) {
      if (bc.ref && !f.refOk) continue;
      for (const [cid, c1rel, c2rel] of [["both", true, true], ["first", true, false], ["second", false, true], ["neither", false, false]] as const) {
        const cand = (rel: boolean, i: number) => {
          const base = rel ? "v" : "w";
          if (bc.cty === "S") return `${base}[${i}]`;
          return bc.chosen.id === "ref" ? base : `${bc.chosen.ty("")}(${base})`;
        };
        // Two candidates from one vector are the same place for a vector itself; for elements, [0] and [1].
        const c1 = cand(c1rel, 0), c2 = cand(c2rel, 1);
        const ty = bc.chosen.ty("");
        const reachRel = f.reach === "both" ? c1rel || c2rel : f.reach === "c1" ? c1rel : c2rel;
        // A helper that picks is a call of its own: its two candidates are two arguments.
        const pickOk = !f.id.includes("pick") && !f.id.startsWith("helper") ? true : callOk([{ mut: bc.chosen.mut, loans: [c1rel ? "v" : "w"] }, { mut: bc.chosen.mut, loans: [c2rel ? "v" : "w"] }]);
        const ok = pickOk && callOk([{ mut: bc.chosen.mut, loans: bc.chosen.byval ? [] : [reachRel ? "v" : "w"] }, { mut: bc.other.mut, loans: ["v"] }]);
        let body: string, damages = true;
        if (bc.chosen.mut) body = `${bc.other.keep("b")} ${bc.chosen.write!("a")} return int(k[0]);`;
        else if (bc.other.mut) body = `${bc.chosen.keep("a")} ${bc.other.write!("b")} return int(k[0]);`;
        else { body = `return ${bc.chosen.read("a")} + ${bc.other.read("b")};`; damages = false; }
        const sig = `int g(${ty} a, ${bc.other.ty("")} b)`;
        const call = (x: string) => `g(${x}, ${bc.otherE})`;
        const src = HEAD + fn(sig, body) + (f.pre?.(ty) ?? "") +
          `int run(bool c, int n) {\n  V v = mkv();\n  V w = mkv();\n  ${f.stmt(ty, c1, c2, call)}\n}\n` +
          "int test() { return run(true, 2) + run(false, 2) + run(false, 1); }\n" + MAIN;
        out.push({
          id: `branch/${bc.id}/${f.id}/${cid}`,
          family: "branch",
          src,
          expect: ok ? "accept" : "refuse",
          why: ok ? "callOk on the join of what may reach the call" : "callOk: a candidate that may reach the call overlaps, one side writable",
          damages,
        });
      }
    }
}

// =============================================================================================
// pack: user variadic templates forwarding a pack to g(P1, P2). Arguments are lvalues of exactly the
// parameter types (std::as_const for the const ones), so a forwarding reference deduces the same kinds
// as g's parameters and the forwarder's own call is callOk on g's kinds; a by-value pack copies what
// it owns and keeps views.
type PForm = { id: string; pre: string; call: (a: string, b: string) => string; byval?: boolean; ban?: string };
const PFORMS: PForm[] = [
  { id: "forward-ref", pre: "template <class... A> int fwd(A&&... a) { return g(std::forward<A>(a)...); }\n", call: (a, b) => `fwd(${a}, ${b})` },
  { id: "lvalue-ref", pre: "template <class... A> int fwdl(A&... a) { return g(a...); }\n", call: (a, b) => `fwdl(${a}, ${b})` },
  { id: "by-value", pre: "template <class... A> int fwdv(A... a) { return g(a...); }\n", call: (a, b) => `fwdv(${a}, ${b})`, byval: true },
  { id: "nested-forward", pre: "template <class... A> int fwd(A&&... a) { return g(std::forward<A>(a)...); }\ntemplate <class... A> int fwd2(A&&... a) { return fwd(std::forward<A>(a)...); }\n", call: (a, b) => `fwd2(${a}, ${b})` },
  { id: "callable-and-pack", pre: "template <class F, class... A> int fwdf(F&& f, A&&... a) { return std::forward<F>(f)(std::forward<A>(a)...); }\n", call: (a, b) => `fwdf([](auto&& x, auto&& y) -> int { return g(x, y); }, ${a}, ${b})` },
  { id: "variadic-lambda", pre: "", call: (a, b) => `[](auto&&... xs) -> int { return g(xs...); }(${a}, ${b})` },
  { id: "fixed-then-pack", pre: "template <class X, class... A> int fwdx(X&& x, A&&... a) { return g(std::forward<X>(x), std::forward<A>(a)...); }\n", call: (a, b) => `fwdx(${a}, ${b})` },
  { id: "apply-tie", pre: "", call: (a, b) => `std::apply(g, std::tie(${a}, ${b}))`, ban: "not-on-library-list" },
  { id: "apply-forward_as_tuple", pre: "", call: (a, b) => `std::apply(g, std::forward_as_tuple(${a}, ${b}))`, ban: "not-on-library-list" },
];
function packPrograms(out: FProg[]) {
  for (const f of PFORMS)
    for (const pr of PAIRS)
      for (const rel of [true, false]) {
        const sig = `int g(${pr.p1.ty("")} a, ${pr.p2.ty("")} b)`;
        const [body, damages] = gBody(pr);
        // Lvalues of the parameter types.
        const lv = (k: PK, ty: "S" | "V", base: string, pos: number) => {
          const e = ty === "S" ? `${base}[0]` : base;
          if (k.id === "cref") return [`std::as_const(${ty === "S" ? `std::as_const(${base})[0]` : base})`, ""];
          if (k.id === "ref") return [e, ""];
          const n = `${k.id}_${base}${pos}`;
          return [n, `const ${k.ty("")} ${n}(${e});`];
        };
        const [a, da] = lv(pr.p1, "V", "v", 1);
        const [b, db] = lv(pr.p2, pr.p2ty, rel ? "v" : "w", 2);
        // A by-value pack copies the vector and string; views stay views.
        const k1 = f.byval && !["span", "cspan", "sv"].includes(pr.p1.id) ? { ...pr.p1, mut: false, byval: true } : pr.p1;
        const k2 = f.byval && !["span", "cspan", "sv"].includes(pr.p2.id) ? { ...pr.p2, mut: false, byval: true } : pr.p2;
        // g(V&) cannot take a copy of a const vector made by value from as_const: by-value packs of a
        // const lvalue give `const V`? No: A deduces V, a copy, which binds to V&. Valid either way.
        const ok = callOk([argOf(k1, true), argOf(k2, rel)]);
        const src = HEAD + fn(sig, body) + f.pre +
          `int test() {\n  V v = mkv();\n  V w = mkv();\n  ${da} ${db}\n  return ${f.call(a, b)};\n}\n` + MAIN;
        out.push({
          id: `pack/${f.id}/${pid(pr)}/${rel ? "overlap" : "disjoint"}`,
          family: "pack",
          src,
          expect: ok && !f.ban ? "accept" : "refuse",
          why: ok ? (f.ban ? `banned:${f.ban}` : "callOk on the deduced parameters") : "callOk: a writable argument overlaps the other",
          ban: f.ban,
          damages: damages && !(f.byval && (k1.byval || k2.byval)),
        });
      }
  // A fold over a pack that writes the first argument and reads the rest, given 2 or 3 more arguments.
  for (const [n, rels] of [[1, [true]], [1, [false]], [2, [true, false]], [2, [false, false]], [2, [false, true]]] as [number, boolean[]][])
    for (const xk of [VK[1], VK[3], VK[0]])
      for (const ek of ["cref", "sv"]) {
        const ps = rels.map((r, i) => (ek === "cref" ? `${r ? "v" : "w"}[${i}]` : `sv${i}`));
        const decls = ek === "sv" ? rels.map((r, i) => `const std::string_view sv${i}(${r ? "v" : "w"}[${i}]);`).join(" ") : "";
        const xe = xk.id === "span" ? "sx" : "v";
        const xd = xk.id === "span" ? "const std::span<S> sx(v);" : "";
        const pk = ek === "cref" ? "const A&..." : "A...";
        const write = xk.write ? xk.write("x") : "";
        const body = `int n = 0; std::vector<std::string_view> ks; (ks.push_back(std::string_view(a)), ...); ${write} for (std::string_view k : ks) n += int(k[0]); return n + int(x.size());`;
        const sig = `template <class... A> int foldk(${xk.ty("")} x, ${pk} a)`;
        const ok = callOk([{ mut: xk.mut, loans: ["v"] }, ...rels.map((r) => ({ mut: false, loans: [r ? "v" : "w"] }))]);
        out.push({
          id: `pack/fold/${xk.id}(V),${ek}x${n}/${rels.map((r) => (r ? "v" : "w")).join("")}`,
          family: "pack",
          src: HEAD + `${sig} {${B(body)}}\n` + `int test() {\n  V v = mkv();\n  V w = mkv();\n  ${xd} ${decls}\n  return foldk(${xe}, ${ps.join(", ")});\n}\n` + MAIN,
          expect: ok ? "accept" : "refuse",
          why: ok ? "callOk" : "callOk: the writable first argument overlaps a pack element",
          damages: !!xk.write,
        });
      }
}

// =============================================================================================
// selfop: operators and members of a class given the object itself, a field, or a part of it.
type Op = { id: string; name: string; pk: PK; ty: "S" | "V" | "K"; ret: "T&" | "T" | "int" | "void" | "bool"; mconst: boolean; sym?: string; chain?: boolean; implicit?: "copy" | "move" };
const opT = (name: string, pk: PK, ty: Op["ty"], ret: Op["ret"], mconst: boolean, sym?: string, chain = false): Op => ({
  id: `${name}(${pk.id}${ty === "K" ? "" : `(${ty})`})${mconst ? "const" : ""}`, name, pk, ty, ret, mconst, sym, chain,
});
const OPS: Op[] = [
  opT("operator+=", KK[0], "K", "T&", false, "+=", true),
  opT("operator+=", SK[0], "S", "T&", false, "+=", true),
  opT("operator+=", SK[3], "S", "T&", false, "+=", true),
  opT("operator<<", SK[0], "S", "T&", false, "<<", true),
  opT("operator-=", VK[4], "V", "T&", false, "-=", true),
  opT("operator|=", KK[2], "K", "T&", false, "|=", true),
  opT("operator*=", KK[1], "K", "T&", false, "*=", true),
  opT("operator==", KK[0], "K", "bool", true, "=="),
  opT("operator+", KK[0], "K", "T", true, "+"),
  opT("merge", KK[0], "K", "void", false),
  opT("absorb", KK[1], "K", "void", false),
  opT("append", SK[3], "S", "void", false),
  opT("assign_items", VK[0], "V", "void", false),
  opT("operator()", SK[0], "S", "int", false),
  // Implicit copy and move assignment: the shape of a[0] = std::move(b[0].children[0]).
  { id: "implicit-copy-assign", name: "operator=", pk: KK[0], ty: "K", ret: "T&", mconst: false, sym: "=", implicit: "copy" },
  { id: "implicit-move-assign", name: "operator=", pk: { ...KK[1], id: "rref" }, ty: "K", ret: "T&", mconst: false, sym: "=", implicit: "move" },
];
const SELF_SRCS: Src[] = [
  { id: "self", ty: "K", e: (_p, s) => s, rel: true },
  { id: "kid", ty: "K", e: (p) => `${p}kids[0]`, rel: true },
  { id: "elem", ty: "S", e: (p) => `${p}items[0]`, rel: true },
  { id: "kid-elem", ty: "S", e: (p) => `${p}kids[0].items[0]`, rel: true },
  { id: "field", ty: "V", e: (p) => `${p}items`, rel: true },
  { id: "kid-field", ty: "V", e: (p) => `${p}kids[0].items`, rel: true },
  { id: "other", ty: "K", e: () => "u", rel: false },
  { id: "other-elem", ty: "S", e: () => "u.items[0]", rel: false },
  { id: "other-field", ty: "V", e: () => "u.items", rel: false },
];
const SELF_FORMS: { id: string; o: string; pre: string; self: string; decl: string; how: "op" | "explicit" | "chain" }[] = [
  { id: "operator", o: "t", pre: "t.", self: "t", decl: "", how: "op" },
  { id: "explicit", o: "t", pre: "t.", self: "t", decl: "", how: "explicit" },
  { id: "alias-ref", o: "r", pre: "t.", self: "t", decl: "T& r = t;", how: "op" },
  { id: "vector-elem", o: "ts[0]", pre: "ts[0].", self: "ts[0]", decl: "std::vector<T> ts(2); fill(ts[0]); fill(ts[1]);", how: "op" },
  { id: "chain", o: "t", pre: "t.", self: "t", decl: "", how: "chain" },
];
function selfopPrograms(out: FProg[]) {
  for (const ck of ["plain", "template"] as const)
    for (const op of OPS)
      for (const sf of SELF_FORMS) {
        if (sf.how === "explicit" && !op.sym) continue;
        if (sf.how === "chain" && (!op.chain || op.pk.mut)) continue;
        for (const src of SELF_SRCS) {
          if (src.ty !== op.ty) continue;
          const arg0 = src.e(sf.pre, sf.self);
          const arg = op.implicit === "move" ? `std::move(${arg0})` : arg0;
          // The callee body: this writable -> free what it owns, then read the argument; else read only.
          // `seen` (a member) takes the read, so the body needs no global.
          const ret = op.ret === "T&" || op.ret === "T" ? " return *this;" : op.ret === "bool" ? " return true;" : op.ret === "int" ? " return 0;" : "";
          const body = op.mconst
            ? `(void)(${op.pk.read("a")});${ret}`
            : `this->items.clear(); this->items.shrink_to_fit(); this->kids.clear(); this->kids.shrink_to_fit(); this->seen += ${op.pk.read("a")};${ret}`;
          // In the class the injected name works; before an out-of-line qualifier the template needs TT<X>.
          const C = ck === "plain" ? "T" : "TT", full = ck === "plain" ? "T" : "TT<X>";
          const tp = ck === "template" ? "template <class X> " : "";
          const q = op.mconst ? " const" : "";
          const mdecl = op.implicit ? "" : `  ${op.ret.replace("T", C)} ${op.name}(${op.pk.ty(C)} a)${q};\n`;
          const def = op.implicit ? "" : `#ifdef BODY\n${tp}${op.ret.replace("T", full)} ${full}::${op.name}(${op.pk.ty(C)} a)${q} { ${body} }\n#endif\n`;
          const head = ck === "plain"
            ? `struct T {\n  V items;\n  std::vector<T> kids;\n  int seen = 0;\n${mdecl}};\n`
            : `template <class X> struct TT {\n  std::vector<X> items;\n  std::vector<TT> kids;\n  int seen = 0;\n${mdecl}};\nusing T = TT<S>;\n`;
          let call: string;
          if (sf.how === "explicit") call = `${sf.o}.${op.name}(${arg})`;
          // The first link takes a fresh non-empty value, so its own body reads nothing freed.
          else if (sf.how === "chain") call = `((${sf.o} ${op.sym} ${op.ty === "K" ? "T()" : op.ty === "S" ? "S(100, 'z')" : "mkv()"}) ${op.sym} ${arg})`;
          else if (op.sym) call = `(${sf.o} ${op.sym} ${arg})`;
          else call = `${sf.o}.${op.name}(${arg})`;
          const ok = callOk([{ mut: !op.mconst, loans: ["v"] }, { mut: op.pk.mut, loans: op.pk.byval ? [] : [src.rel ? "v" : "w"] }]);
          const fill = `void fill(T& k) { k.items = mkv(); k.kids.resize(2); for (T& c : k.kids) c.items = mkv(); }\n`;
          const srcText = HEAD + head + def + fill +
            `int test() {\n  T t; fill(t);\n  T u; fill(u);\n  ${sf.decl}\n  (void)${call};\n  return int(t.items.size());\n}\n` + MAIN;
          out.push({
            id: `selfop/${ck}/${op.id}/${sf.id}/${src.id}`,
            family: "selfop",
            src: srcText,
            expect: ok ? "accept" : "refuse",
            why: ok ? "callOk" : "callOk: the object or the argument is writable and they overlap",
            // An implicit assignment's damage is what the compiler-written body does to an overlapping source.
            damages: op.implicit ? src.rel : !op.mconst,
          });
        }
      }
}

// =============================================================================================
// except: a borrow taken before a throw and used in the handler or after the try. Not modeled (the
// model has an exception only as the end of each scope it leaves). Stated rule: refused iff a write that
// may move or free the borrowed object lies on some path from the borrow to its use, normal or
// exceptional. Every accepted program whose body damages is run under ASan.
type XBorrow = { id: string; decl: string; use: string };
const XBORROWS: XBorrow[] = [
  { id: "cref", decl: "const S& k = TGT[0];", use: "int(k.size())" },
  { id: "string_view", decl: "std::string_view k = TGT[0];", use: "int(k[0])" },
  { id: "iterator", decl: "V::const_iterator k = TGT.cbegin();", use: "int(k->size())" },
  { id: "span", decl: "std::span<const S> k(TGT);", use: "int(k[0].size())" },
];
type XShape = { id: string; body: (b: string, u: string, w: string) => string; writes: boolean };
// `w` is the write (grow(TGT) frees what TGT holds, then throws; growNo frees and returns).
const XSHAPES: XShape[] = [
  { id: "callee-throws/use-in-handler", body: (b, u, w) => `${b}\n  try { ${w}; } catch (...) { return ${u}; }\n  return 0;`, writes: true },
  { id: "callee-throws/use-after-try", body: (b, u, w) => `${b}\n  try { ${w}; } catch (...) {}\n  return ${u};`, writes: true },
  { id: "write-then-throw/use-in-handler", body: (b, u, w) => `${b}\n  try { ${w.replace("grow", "growNo")}; throw 1; } catch (int) { return ${u}; }\n  return 0;`, writes: true },
  { id: "nested-try/use-in-outer", body: (b, u, w) => `${b}\n  try { try { ${w}; } catch (char) {} } catch (...) { return ${u}; }\n  return 0;`, writes: true },
  { id: "write-in-handler/use-after", body: (b, u, w) => `${b}\n  try { throw 1; } catch (...) { ${w.replace("grow", "growNo")}; }\n  return ${u};`, writes: true },
  { id: "rethrow/use-in-outer", body: (b, u, w) => `${b}\n  try { try { ${w}; } catch (...) { throw; } } catch (...) { return ${u}; }\n  return 0;`, writes: true },
  { id: "borrow-in-try/use-in-handler", body: (b, u, w) => `try { ${b} ${w}; (void)${u}; } catch (...) {}\n  return 0;`, writes: true },
  { id: "catch-by-ref-write/use-after", body: (b, u, w) => `${b}\n  try { throw std::string(\"e\"); } catch (const std::string& e) { (void)e.size(); ${w.replace("grow", "growNo")}; }\n  return ${u};`, writes: true },
  { id: "loop-throw/use-next-iteration", body: (b, u, w) => `${b}\n  int s = 0;\n  for (int i = 0; i < 2; i++) { try { if (i == 0) ${w}; s += ${u}; } catch (...) {} }\n  return s;`, writes: true },
  { id: "no-write/use-in-handler", body: (b, u) => `${b}\n  try { throw 1; } catch (...) { return ${u}; }\n  return 0;`, writes: false },
];
function exceptPrograms(out: FProg[]) {
  for (const xb of XBORROWS)
    for (const xs of XSHAPES)
      for (const [tid, tgtRel] of [["same", true], ["other", false]] as const) {
        const b = xb.decl.replace(/TGT/g, "v"), u = xb.use;
        const w = `grow(${tgtRel ? "v" : "w"})`;
        const refuse = xs.writes && tgtRel;
        const src = HEAD +
          "void grow(V& x) { x.clear(); x.shrink_to_fit(); x.resize(8); throw 1; }\n" +
          "void growNo(V& x) { x.clear(); x.shrink_to_fit(); x.resize(8); }\n" +
          `int run(V& v, V& w) {\n  ${xs.body(b, u, w)}\n}\n` +
          "int test() { V v = mkv(); V w = mkv(); return run(v, w); }\n" + MAIN;
        out.push({
          id: `except/${xb.id}/${xs.id}/${tid}`,
          family: "except",
          src,
          expect: refuse ? "refuse" : "accept",
          why: refuse ? "a write to the borrowed vector lies between the borrow and its use" : "no write to the borrowed vector before the use",
          damages: xs.writes && tgtRel,
        });
      }
}

export function familyPrograms(): FProg[] {
  const out: FProg[] = [];
  thisargPrograms(out);
  indirectPrograms(out);
  itrangePrograms(out);
  branchPrograms(out);
  packPrograms(out);
  selfopPrograms(out);
  exceptPrograms(out);
  const ids = new Set<string>();
  for (const p of out) {
    if (ids.has(p.id)) throw new Error(`families: duplicate id ${p.id}`);
    ids.add(p.id);
  }
  return out;
}
