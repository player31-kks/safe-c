// Family nested: borrows of borrows. A container of views (vector, span, array, optional, a view class)
// holds views (span, string_view, a vector iterator, a view class) of target data; a borrow is taken
// through both levels (o[0][0], front(), range-for, a structured binding), something is written (through
// the same view, through another view of the same or another target, through the outer container, or the
// target itself), and the borrow is used. Depth 3 puts one more container between the two.
//
// The expected verdict comes from `oracle` below, a transcription of the checker in
// safe-c-lean/SafeCxx/Defs.lean (and, for a function given a container of views, Compose.lean), never
// from the compiler. A shape the model does not describe is not guessed: it is NOT MODELED, counted by
// reason, and only run under ASan if the compiler accepts it.

// ---------------------------------------------------------------------------------------------
// The model (Defs.lean). An element is "f<n>" (El.fld n), "*" (El.star), "**" (El.any) or "i<n>"
// (El.idx n). A loan is a base and its elements.

type El = string;
type Loan = { base: string; els: El[] };
const CAP = 4; // Holes.lean: `def cap : Nat := 4`
const isFld = (e: El) => e.startsWith("f");
const isIdx = (e: El) => e.startsWith("i");

// Defs.lean `ov`: rule 3 on the elements.
function ov(p: El[], q: El[]): boolean {
  if (!p.length || !q.length) return true;
  const [a, b] = [p[0], q[0]];
  if (isFld(a) && isFld(b)) return a === b && ov(p.slice(1), q.slice(1));
  if (isIdx(a) && isIdx(b)) return a === b && ov(p.slice(1), q.slice(1));
  return true;
}
// Defs.lean `mayOv`.
const mayOv = (a: Loan, b: Loan) => a.base === b.base && ov(a.els, b.els);
// Defs.lean `hasStar`: a `*`, `**` or `idx` anywhere.
const hasStar = (p: El[]) => p.some((e) => !isFld(e));
// Defs.lean `hit`: rule 4's walk of the common prefix.
function hit(q: El[], p: El[]): boolean {
  if (!q.length) return false;
  if (!p.length) return hasStar(q);
  const [a, b] = [q[0], p[0]];
  const qt = q.slice(1), pt = p.slice(1);
  if (isFld(a)) return isFld(b) ? (a === b ? hit(qt, pt) : hasStar(qt)) : hasStar(q);
  if (a === "**") return true;
  if (a === "*") return b === "*" || isIdx(b) ? hit(qt, pt) : true;
  // a is idx k
  if (isIdx(b)) return a === b ? hit(qt, pt) : true;
  if (b === "*") return hit(qt, pt);
  return true;
}
// Defs.lean `flag`: a modifying operation at P invalidates the held loan Q.
const flag = (Q: Loan, P: Loan) => mayOv(Q, P) && (hit(Q.els, P.els) || CAP <= Q.els.length);

// Defs.lean `Op` and `Op.apply`: fld, own (`*`), call (`**`), thru (nothing; idx becomes `*`), pass k.
type Op = "own" | "call" | "thru" | `fld${number}` | `pass${number}`;
const ext = (L: Loan, e: El): Loan => (L.els.length < CAP ? { base: L.base, els: [...L.els, e] } : L);
function apply(o: Op, L: Loan): Loan {
  if (o === "own") return ext(L, "*");
  if (o === "call") return ext(L, "**");
  if (o === "thru") return { base: L.base, els: L.els.map((e) => (isIdx(e) ? "*" : e)) };
  if (o.startsWith("fld")) return ext(L, `f${o.slice(3)}`);
  return ext(L, `i${o.slice(4)}`);
}
const applyOps = (os: Op[], L: Loan) => os.reduce((l, o) => apply(o, l), L);

// Defs.lean `Src`, `Ex`, `ElemKind`, `Ins`.
type Ex = { place?: string; held?: string; ops: Op[] };
type Kind = { mutable: boolean; owns: boolean };
type Ins =
  | { bor: string; e: Ex }
  | { modify: Ex }
  | { use: string }
  | { multi: string; es: [string, Kind][] };

// Defs.lean `callOk` and `multiOk` (moves = mutable && owns).
function callOk(args: { mutable: boolean; loans: Loan[] }[]) {
  const noOv = (a: Loan[], b: Loan[]) => a.every((l) => b.every((m) => !mayOv(l, m)));
  for (let i = 0; i < args.length; i++)
    for (let j = i + 1; j < args.length; j++) {
      const [a, b] = [args[i], args[j]];
      if ((a.mutable && !noOv(a.loans, b.loans)) || (b.mutable && !noOv(b.loans, a.loans))) return false;
    }
  return true;
}
const multiOk = (es: [Kind, Loan[]][]) => callOk(es.map(([k, loans]) => ({ mutable: k.mutable && k.owns, loans })));

// Defs.lean `check` (runA with `flag` and `multiOk`): false at the first step `stepA` refuses. Returns
// the index of the refused step, or -1. No scope ends here, so `dead` is never set.
function check(is: Ins[]): number {
  const bor = new Map<string, [Loan, boolean][]>();
  const valid = (r: string) => (bor.get(r) ?? []).every((x) => x[1]);
  const evalA = (e: Ex): Loan[] | null => {
    if (e.place !== undefined) return [applyOps(e.ops, { base: e.place, els: [] })];
    if (!valid(e.held!)) return null;
    return (bor.get(e.held!) ?? []).map((x) => applyOps(e.ops, x[0]));
  };
  for (let n = 0; n < is.length; n++) {
    const i = is[n];
    if ("bor" in i) {
      const ls = evalA(i.e);
      if (!ls) return n;
      bor.set(i.bor, ls.map((L) => [L, true]));
    } else if ("modify" in i) {
      const ls = evalA(i.modify);
      if (!ls) return n;
      for (const [r, xs] of bor) bor.set(r, xs.map(([Q, ok]) => [Q, ok && !ls.some((P) => flag(Q, P))]));
    } else if ("use" in i) {
      if (!valid(i.use)) return n;
    } else {
      if (!i.es.every(([r]) => valid(r))) return n;
      if (!multiOk(i.es.map(([r, k]) => [k, (bor.get(r) ?? []).map((x) => x[0])]))) return n;
      bor.set(i.multi, i.es.flatMap(([r]) => bor.get(r) ?? []));
    }
  }
  return -1;
}

// ---------------------------------------------------------------------------------------------
// The shapes.

type T = "Node" | "int" | "char";
type Inner = "span" | "sv" | "iter" | "vcspan" | "vcstr";
type Cont = "vector" | "span" | "array" | "optional" | "vc";
type Mode = "local" | "val" | "cref" | "ref";
type Form = "index" | "front" | "rangefor" | "sbind";
type Write = "none" | "same" | "other" | "outer" | "target" | "target-other" | "target-indep";
type Data = "indep" | "overlap";
// rc: a two-view carrier returned by a helper (dimension "returned"); its two views stand where a
// 2-element std::array's would. gen: the target type is spelled `T` (dimension "template"); both:
// the body is written so one template compiles for int and Node (V(x), `if constexpr`, mkv<T>()).
type RC = "pair" | "tuple" | "cls";
type Shape = { level: 2 | 3; mid?: "vector" | "span"; mode: Mode; cont: Cont; inner: Inner; t: T; form: Form; child: boolean; write: Write; data: Data; gen?: boolean; both?: boolean; rc?: RC };

const INNER_T: Record<Inner, T[]> = { span: ["Node", "int"], sv: ["char"], iter: ["Node", "int"], vcspan: ["Node", "int"], vcstr: ["char"] };
const VIEW_CLASS = new Set<string>(["vcspan", "vcstr", "vc"]);
// What a write through each inner element kind may do (Defs.lean ElemKind): span<T> and a vector
// iterator can write; a string_view cannot. owns: what it points to may own memory (Node).
const KIND = (inner: Inner, t: T): Kind => ({ mutable: inner !== "sv", owns: t === "Node" });

export const NESTED_INCLUDES = ["array", "optional", "ranges", "span", "string", "string_view", "tuple", "type_traits", "utility", "vector"].map((h) => `#include <${h}>\n`).join("");
const HEADER =
  NESTED_INCLUDES +
  `struct Node { std::vector<Node> children; int value = 42; };
inline std::vector<Node> mk() {
  std::vector<Node> r(2);
  for (Node &n : r) n.children.resize(2);
  return r;
}
template <class T> class [[gsl::Pointer]] VSp { std::span<T> s_; public: explicit VSp(std::span<T> s) : s_(s) {} std::span<T> get() const { return s_; } };
class [[gsl::Pointer]] VStr { std::string &s_; public: explicit VStr(std::string &s) : s_(s) {} std::string &get() const { return s_; } };
// For a template instantiated with both int and Node: one spelling that compiles for either.
inline int V(const Node &n) { return n.value; }
inline int V(int i) { return i; }
template <class T> std::vector<T> mkv() {
  if constexpr (std::is_same_v<T, Node>) return mk();
  else return std::vector<T>(4, 1);
}
template <class X> class [[gsl::Pointer]] Two { X a_, b_; public: Two(X a, X b) : a_(a), b_(b) {} X a() const { return a_; } X b() const { return b_; } };
template <class E> class [[gsl::Pointer]] OV { std::span<E> s_; public: explicit OV(std::span<E> s) : s_(s) {} std::span<E> get() const { return s_; } };
`;
const MAIN = `#ifdef BODY\nint main() { test(); return 0; }\n#endif\n`;

const tn = (s: Shape) => (s.gen ? "T" : s.t);
const tyn = (s: Shape) => (s.gen ? "typename " : "");
const xty = (s: Shape) =>
  ({ span: `std::span<${tn(s)}>`, sv: "std::string_view", iter: `${tyn(s)}std::vector<${tn(s)}>::iterator`, vcspan: `VSp<${tn(s)}>`, vcstr: "VStr" })[s.inner];
const mkX = (s: Shape, d: string) =>
  ({ span: `std::span<${tn(s)}>(${d})`, sv: `std::string_view(${d})`, iter: `${d}.begin()`, vcspan: `VSp<${tn(s)}>(std::span<${tn(s)}>(${d}))`, vcstr: `VStr(${d})` })[s.inner];
const emptyX = (s: Shape) =>
  ({ span: `std::span<${tn(s)}>()`, sv: "std::string_view()", iter: `${tyn(s)}std::vector<${tn(s)}>::iterator()`, vcspan: `VSp<${tn(s)}>(std::span<${tn(s)}>())`, vcstr: null })[s.inner];
const midTy = (s: Shape) => (s.mid === "vector" ? `std::vector<${xty(s)}>` : `std::span<${xty(s)}>`);
// The element type of the outer container, and how many elements it holds.
const ety = (s: Shape) => (s.level === 2 ? xty(s) : midTy(s));
const count = (s: Shape) => (s.rc ? 2 : s.level === 3 || s.cont === "optional" ? 1 : 2);
const contTy = (s: Shape) => {
  const e = ety(s);
  if (s.rc) return { pair: `std::pair<${e}, ${e}>`, tuple: `std::tuple<${e}, ${e}>`, cls: `Two<${e}>` }[s.rc];
  return { vector: `std::vector<${e}>`, span: `std::span<${e}>`, array: `std::array<${e}, ${count(s)}>`, optional: `std::optional<${e}>`, vc: `OV<${e}>` }[s.cont];
};
const paramTy = (s: Shape) => (s.mode === "val" ? contTy(s) : s.mode === "cref" ? `const ${contTy(s)} &` : `${contTy(s)} &`);

// Data and the container `o`, built in test().
function build(s: Shape) {
  const data =
    s.t === "char"
      ? `  std::string d1(40, 'a'), d2(40, 'b'), d3(40, 'c');\n`
      : `  std::vector<${tn(s)}> d1 = ${s.both ? "mkv<T>()" : s.t === "Node" ? "mk()" : `std::vector<${tn(s)}>(4, 1)`}, d2 = d1, d3 = d1;\n`;
  const second = s.data === "overlap" ? "d1" : "d3";
  let pre = "";
  let elems: string[];
  if (s.level === 2) elems = [mkX(s, "d1"), mkX(s, second)].slice(0, count(s));
  else {
    pre = `  std::vector<${xty(s)}> m;\n  m.push_back(${mkX(s, "d1")});\n  m.push_back(${mkX(s, second)});\n`;
    elems = [s.mid === "vector" ? "m" : `std::span<${xty(s)}>(m)`];
  }
  const e = ety(s);
  const pushes = (v: string) => elems.map((x) => `  ${v}.push_back(${x});\n`).join("");
  const o = {
    vector: `  std::vector<${e}> o;\n${pushes("o")}`,
    array: `  std::array<${e}, ${count(s)}> o{${elems.join(", ")}};\n`,
    // Braces: `T o(U(d1))` declares a function.
    optional: `  std::optional<${e}> o{${elems[0]}};\n`,
    ...(s.rc ? { array: `  ${contTy(s)} o{${elems.join(", ")}};\n` } : {}),
    span: `  std::vector<${e}> c;\n${pushes("c")}  std::span<${e}> o(c);\n`,
    vc: `  std::vector<${e}> c;\n${pushes("c")}  OV<${e}> o{std::span<${e}>(c)};\n`,
  }[s.cont];
  return data + pre + o;
}

// Expressions inside the function that holds `o`.
const RC_AT: Record<RC, (i: number) => string> = { pair: (i) => (i ? "o.second" : "o.first"), tuple: (i) => `std::get<${i}>(o)`, cls: (i) => (i ? "o.b()" : "o.a()") };
const outerAt = (s: Shape, i: number) => (s.rc ? RC_AT[s.rc](i) : s.cont === "optional" ? "(*o)" : s.cont === "vc" ? `o.get()[${i}]` : `o[${i}]`);
const outerFront = (s: Shape) => (s.cont === "optional" ? "o.value()" : s.cont === "vc" ? "o.get().front()" : "o.front()");
// The inner element i (a view), by index.
const innerAt = (s: Shape, i: number) => (s.level === 2 ? outerAt(s, i) : `${outerAt(s, 0)}[${i}]`);
// Target element 0 through an inner element.
const tgtIndex = (s: Shape, x: string) => (s.inner === "iter" ? `(*${x})` : VIEW_CLASS.has(s.inner) ? `${x}.get()[0]` : `${x}[0]`);
const tgtFront = (s: Shape, x: string) => (s.inner === "iter" ? `(*${x})` : VIEW_CLASS.has(s.inner) ? `${x}.get().front()` : `${x}.front()`);
const val = (s: Shape, x: string) => (s.both ? `V(${x})` : s.t === "Node" ? `${x}.value` : x);
function realloc(s: Shape, x: string): string {
  if (s.both) return `if constexpr (std::is_same_v<T, Node>) ${tgtIndex(s, x)}.children.assign(100, T{}); else ${tgtIndex(s, x)} = 5;`;
  if (s.t === "Node") return `${tgtIndex(s, x)}.children.assign(100, ${tn(s)}{});`;
  if (s.t === "int") return `${tgtIndex(s, x)} = 5;`;
  return s.inner === "vcstr" ? `${x}.get().append(1000, 'x');` : `${tgtIndex(s, x)} = 'x';`;
}
const reallocTarget = (s: Shape, d: string) => (s.both ? `${d}.assign(100, T{});` : s.t === "Node" ? `${d}.assign(100, ${tn(s)}{});` : s.t === "int" ? `${d}.assign(100, 7);` : `${d}.append(1000, 'x');`);

function writeStmt(s: Shape): string | null {
  if (s.write === "none") return "";
  if (s.write === "same") return realloc(s, innerAt(s, 0));
  if (s.write === "other") return realloc(s, innerAt(s, 1));
  if (s.write === "target") return reallocTarget(s, "d1");
  if (s.write === "target-other") return reallocTarget(s, "d3");
  if (s.write === "target-indep") return reallocTarget(s, "d2");
  // outer: change the outermost container itself.
  const n = count(s) - 1;
  if (s.rc) return s.rc === "cls" ? null : s.rc === "pair" ? `o.second = ${mkX(s, "d2")};` : `std::get<1>(o) = ${mkX(s, "d2")};`;
  const neu = s.level === 3 ? `${midTy(s)}()` : s.mode === "local" ? mkX(s, "d2") : emptyX(s);
  if (neu === null) return null;
  if (s.mode === "local") return { vector: `o.push_back(${neu});`, array: `o[${n}] = ${neu};`, optional: `o.emplace(${neu});`, span: `c.push_back(${neu});`, vc: `c.push_back(${neu});` }[s.cont];
  return { vector: `o.push_back(${neu});`, array: `o[${n}] = ${neu};`, optional: "o.reset();", span: `o[${n}] = ${neu};`, vc: `o.get()[${n}] = ${neu};` }[s.cont];
}

// The body that borrows, writes and uses.
function body(s: Shape): string | null {
  const w = writeStmt(s);
  if (w === null) return null;
  const ch = s.child ? ".children[0]" : "";
  const use = `sink += ${val(s, "x")};`;
  if (s.form === "rangefor") {
    const range = VIEW_CLASS.has(s.inner) ? `${innerAt(s, 0)}.get()` : innerAt(s, 0);
    return `  for (auto &e : ${range}) {\n    auto &x = e${ch};\n    ${w}\n    ${use}\n    break;\n  }\n`;
  }
  let pre = "", el0: string;
  if (s.form === "sbind") {
    pre = `  auto &[${Array.from({ length: count(s) }, (_, i) => `a${i}`).join(", ")}] = o;\n`;
    el0 = s.level === 2 ? "a0" : "a0[0]";
  } else if (s.form === "front") el0 = s.level === 2 ? outerFront(s) : `${outerFront(s)}.front()`;
  else el0 = innerAt(s, 0);
  const tgt = s.form === "front" ? tgtFront(s, el0) : tgtIndex(s, el0);
  return `${pre}  auto &x = ${tgt}${ch};\n  ${w}\n  ${use}\n`;
}

// ---------------------------------------------------------------------------------------------
// The oracle: the shape as a program of Defs.lean instructions, or why the model does not describe it.

const FC: Op = "fld0"; // Node::children

function notModeled(s: Shape): string | undefined {
  if (VIEW_CLASS.has(s.inner) || s.cont === "vc") return "view class (README: Not modeled)";
  // A borrow holds one set of loans (Defs.lean St.bor). For a container of views `multi` gives access
  // through it the elements' loans, but a view OF such a container is a `bor` of the container's own
  // places, and rule 2 has no step from there to what its elements point to.
  if (s.mode === "local" && s.cont === "span") return "view of a container of views";
  if (s.level === 3 && s.mid === "span") return "view of a container of views";
  // Compose.lean binds element k of a `.many` parameter to one place (ElemsAt); an element that itself
  // holds several borrows is not one place.
  if (s.mode !== "local" && s.level === 3) return "parameter whose elements hold several borrows";
  return undefined;
}

// Returns the instruction list: test()'s, then (for a parameter) f's. Bases: d1, d2, d3, o, p (f's
// parameter). Borrow ids: s0, s1 (the inner views), m (depth 3 middle), o, it, x.
function program(s: Shape): { caller: Ins[]; callee?: Ins[]; pre: Ins[]; body: Ins[] } {
  const k = KIND(s.inner, s.t);
  // Every inner view is made from an owner: span(d), string_view(d), d.begin() (rule 2: own adds `*`).
  const caller: Ins[] = [
    { bor: "s0", e: { place: "d1", ops: ["own"] } },
    ...(count(s) > 1 || s.level === 3 ? [{ bor: "s1", e: { place: s.data === "overlap" ? "d1" : "d3", ops: ["own"] as Op[] } }] : []),
  ];
  const elems: [string, Kind][] = count(s) > 1 || s.level === 3 ? [["s0", k], ["s1", k]] : [["s0", k]];
  if (s.level === 2) caller.push({ multi: "o", es: elems });
  else {
    caller.push({ multi: "m", es: elems });
    // One middle element: multiOk on one element compares nothing, so its kind does not matter.
    caller.push({ multi: "o", es: [["m", { mutable: k.mutable, owns: true }]] });
  }
  // Through the container: `views[i][j]` is ⟨.held o, [thru]⟩ in the function that made it (Holes.lean
  // localBody), `pl pv [own, thru]` in a function given it (Holes.lean visitBody).
  const through = (extra: Op[]): Ex => (s.mode === "local" ? { held: "o", ops: ["thru", ...extra] } : { place: "p", ops: ["own", "thru", ...extra] });
  const xOps: Op[] = s.child ? [FC, "own"] : [];
  const body: Ins[] = [];
  if (s.form === "rangefor") body.push({ bor: "it", e: through([]) }, { use: "it" });
  body.push({ bor: "x", e: through(xOps) });
  const wr = s.t === "Node" ? [FC] : [];
  if (s.write === "same" || s.write === "other") body.push({ modify: through(wr) });
  else if (s.write === "target") body.push({ modify: { place: "d1", ops: [] } });
  else if (s.write === "target-other") body.push({ modify: { place: "d3", ops: [] } });
  else if (s.write === "target-indep") body.push({ modify: { place: "d2", ops: [] } });
  else if (s.write === "outer") {
    const base = s.mode === "local" ? "o" : "p";
    // push_back, emplace, reset change the container; o[n] = v changes its element n.
    const elemWrite = s.cont === "array" || (s.mode !== "local" && s.cont === "span");
    body.push({ modify: { place: base, ops: elemWrite ? ["own"] : [] } });
  }
  body.push({ use: "x" });
  // In range-for, the break after the use ends the loop: the iterator is not used again.
  return s.mode === "local" ? { caller: [...caller, ...body], pre: caller, body } : { caller, callee: body, pre: caller, body };
}

// dim: which dimension made it ("base" is the cross product below; the others are made in the Dimensions section). base: for the template
// dimension, the id of the same shape without a template, whose compiler verdict it must equal.
export type NestedProg = { id: string; src: string; expect: "accept" | "refuse"; why: string; ban?: string; shape: string; nm?: string; dim: string; base?: string };

function oracle(s: Shape): { expect: "accept" | "refuse"; why: string } {
  return judge(program(s));
}
function judge(p: { caller: Ins[]; callee?: Ins[] }): { expect: "accept" | "refuse"; why: string } {
  const c = check(p.caller);
  if (c >= 0) return { expect: "refuse", why: `check: step ${c} of the caller refused (${"multi" in p.caller[c] ? "multiOk" : "rule 4"})` };
  if (p.callee) {
    const f = check(p.callee);
    if (f >= 0) return { expect: "refuse", why: `check: step ${f} of f refused (rule 4)` };
  }
  return { expect: "accept", why: "check accepts" };
}

const T_OF: Record<T, string> = { Node: "Node", int: "int", char: "string" };

export function nestedPrograms(): { progs: NestedProg[]; notModeled: NestedProg[] } {
  const progs: NestedProg[] = [], notModeledList: NestedProg[] = [];
  const shapes: Shape[] = [];
  const levels: [2 | 3, ("vector" | "span")?][] = [[2], [3, "vector"], [3, "span"]];
  for (const [level, mid] of levels)
    for (const mode of ["local", "val", "cref", "ref"] as Mode[])
      for (const cont of ["vector", "span", "array", "optional", "vc"] as Cont[]) {
        // By value only for a view (span, view class).
        if (mode === "val" && cont !== "span" && cont !== "vc") continue;
        for (const inner of ["span", "sv", "iter", "vcspan", "vcstr"] as Inner[])
          for (const t of INNER_T[inner])
            for (const form of ["index", "front", "rangefor", "sbind"] as Form[]) {
              if (form === "sbind" && cont !== "array") continue;
              for (const child of t === "Node" ? [false, true] : [false])
                for (const write of ["none", "same", "other", "outer", "target", "target-other", "target-indep"] as Write[]) {
                  // The targets are test()'s locals: f cannot name them.
                  if (mode !== "local" && write.startsWith("target")) continue;
                  // An optional holds one view: there is no other one at depth 2.
                  if (write === "other" && level === 2 && cont === "optional") continue;
                  for (const data of ["indep", "overlap"] as Data[]) {
                    // Overlapping views matter where the second one is used or the value is formed.
                    if (data === "overlap" && !(write === "none" || write === "other")) continue;
                    if (data === "overlap" && level === 2 && cont === "optional") continue;
                    shapes.push({ level, mid, mode, cont, inner, t, form, child, write, data });
                  }
                }
            }
      }
  for (const s of shapes) {
    const b = body(s);
    if (b === null) continue; // no empty view class to store (VStr needs a string)
    const fn = s.mode === "local" ? "" : `void f(${paramTy(s)}o) {\n  int sink = 0;\n${b}  (void)sink;\n}\n`;
    const test =
      s.mode === "local"
        ? `void test() {\n${build(s)}  int sink = 0;\n${b}  (void)sink;\n}\n`
        : `void test() {\n${build(s)}  f(o);\n}\n`;
    const src = HEADER + fn + test + MAIN;
    const lvl = s.level === 2 ? "L2" : `L3-${s.mid}`;
    const shape = `${lvl}/${s.mode}-${s.cont}/${s.inner}<${T_OF[s.t]}>`;
    const id = `nested/${shape}/${s.form}${s.child ? "-child" : ""}/${s.write}/${s.data}`;
    const nm = notModeled(s);
    if (nm) {
      // Kept to a sample, since they are only run for ASan: view classes at depth 2, and at depth 3
      // the index form alone.
      if (s.level === 3 && (s.form !== "index" || nm.startsWith("view class"))) continue;
      notModeledList.push({ id, src, expect: "accept", why: `not modeled: ${nm}`, shape, nm, dim: "base" });
      continue;
    }
    const o = oracle(s);
    // A parameter that is a non-const reference to a view is refused by its own rule (README).
    const ban = banOf(s);
    progs.push({ id, src, expect: ban ? "refuse" : o.expect, why: ban ? `banned:${ban} (model: ${o.why})` : o.why, ban, shape, dim: "base" });
    if (!nm && s.t !== "char") templatePrograms(s, id, progs);
  }
  returnedPrograms(progs);
  loopPrograms(progs);
  rangesPrograms(notModeledList);
  return { progs, notModeled: notModeledList };
}

// ---------------------------------------------------------------------------------------------
// Dimensions: the base shapes again, each wrapped in one more way a borrow can hide. Where the wrapper
// does not change what the program does, the expected verdict is the base shape's; where the model has
// no way to say it, the program is NOT MODELED and only run under ASan if the compiler accepts it.

const banOf = (s: Shape) => (s.mode === "ref" && s.cont === "span" ? "non-const-ref-to-view" : undefined);
const fnBody = (s: Shape) => `  int sink = 0;\n${body(s)}  (void)sink;\n`;
const AUTO_PARAM: Record<Mode, string> = { local: "", val: "auto ", cref: "const auto &", ref: "auto &" };
const renamed = (id: string, dim: string, v: string) => id.replace(/^nested\//, `nested-${dim}/${v}/`);

// template: the same program with the function generic over the target type, instantiated with that
// type. A template is checked per instantiation, so the verdict is the base program's. `both`
// instantiates one template with int and then Node, so a verdict kept from the first instantiation
// shows as a false accept of the second.
function templatePrograms(s: Shape, baseId: string, out: NestedProg[]) {
  const o = oracle(s), ban = banOf(s);
  const g: Shape = { ...s, gen: true };
  const shape = `template/${s.mode}`;
  const add = (v: string, src: string, ex = o, base = [baseId]) =>
    out.push({ id: renamed(baseId, "template", v), src: HEADER + src + MAIN, expect: ban ? "refuse" : ex.expect, why: ban ? `banned:${ban} (model: ${ex.why})` : ex.why, ban, shape: `${shape}/${v}`, dim: "template", base });
  const t = s.t;
  if (s.mode === "local") {
    add("fn", `template <class T> void g() {\n${build(g)}${fnBody(g)}}\nvoid test() { g<${t}>(); }\n`);
    add("lambda", `void test() {\n  auto g = [](auto tag) {\n    using T = decltype(tag);\n${build(g)}${fnBody(g)}  };\n  g(${t}{});\n}\n`);
    add("class", `template <class T> struct W {\n  void run() {\n${build(g)}${fnBody(g)}  }\n};\nvoid test() {\n  W<${t}> w;\n  w.run();\n}\n`);
  } else {
    add("fn", `template <class T> void f(${paramTy(g)}o) {\n${fnBody(g)}}\nvoid test() {\n${build(s)}  f<${t}>(o);\n}\n`);
    add("auto", `void f(${AUTO_PARAM[s.mode]}o) {\n${fnBody(s)}}\nvoid test() {\n${build(s)}  f(o);\n}\n`);
    add("lambda", `void test() {\n${build(s)}  auto f = [](${AUTO_PARAM[s.mode]}o) {\n${fnBody(s)}  };\n  f(o);\n}\n`);
    add("class", `template <class T> struct W {\n  void run(${paramTy(g)}o) {\n${fnBody(g)}  }\n};\nvoid test() {\n${build(s)}  W<${t}> w;\n  w.run(o);\n}\n`);
  }
  // One template, int first and then Node. Only shapes whose body compiles for both (no .children).
  if (t !== "Node" || s.child) return;
  const b: Shape = { ...s, gen: true, both: true };
  const oi = oracle({ ...s, t: "int" });
  const ex = o.expect === "refuse" || oi.expect === "refuse" ? { expect: "refuse" as const, why: `int: ${oi.why}; Node: ${o.why}` } : o;
  const intId = baseId.replace("<Node>", "<int>");
  if (s.mode === "local") add("both", `template <class T> void g() {\n${build(b)}${fnBody(b)}}\nvoid test() {\n  g<int>();\n  g<Node>();\n}\n`, ex, [baseId, intId]);
  else add("both", `template <class T> void f(${paramTy(b)}o) {\n${fnBody(b)}}\ntemplate <class T> void h() {\n${build(b)}  f<T>(o);\n}\nvoid test() {\n  h<int>();\n  h<Node>();\n}\n`, ex, [baseId, intId]);
}

// Local level-2 shapes for the dimensions below: (cont, inner, t, child, write, data) with the base
// family's filters.
function localShapes(conts: Cont[], inners: Inner[], forms: Form[], writes: Write[]): Shape[] {
  const r: Shape[] = [];
  for (const cont of conts)
    for (const inner of inners)
      for (const t of INNER_T[inner])
        for (const form of forms) {
          if (form === "sbind" && cont !== "array") continue;
          for (const child of t === "Node" ? [false, true] : [false])
            for (const write of writes) {
              if (write === "other" && cont === "optional") continue;
              for (const data of ["indep", "overlap"] as Data[]) {
                if (data === "overlap" && !(write === "none" || write === "other")) continue;
                if (data === "overlap" && cont === "optional") continue;
                r.push({ level: 2, mode: "local", cont, inner, t, form, child, write, data });
              }
            }
        }
  return r;
}
const ALL_WRITES: Write[] = ["none", "same", "other", "outer", "target", "target-other", "target-indep"];
const tail = (s: Shape) => `${s.inner}<${T_OF[s.t]}>/${s.form}${s.child ? "-child" : ""}/${s.write}/${s.data}`;

// returned: a helper builds the carrier from the data it is given and returns it by value; test()
// writes and uses. The helper is transparent to the model (its result holds the loans of what it was
// given), so the verdict is the inline program's: overlap formed in the helper is refused there or
// at the caller. A pair, a tuple or a two-view class stands where a 2-element std::array would.
function returnedPrograms(out: NestedProg[]) {
  const shapes = [
    ...localShapes(["vector", "array", "optional"], ["span", "sv", "iter"], ["index", "front", "rangefor", "sbind"], ALL_WRITES),
    ...(["pair", "tuple", "cls"] as RC[]).flatMap((rc) => localShapes(["array"], ["span", "sv", "iter"], ["index"], ALL_WRITES).map((s) => ({ ...s, rc }))),
  ];
  for (const s of shapes) {
    const b = body(s);
    if (b === null) continue; // a two-view class has no setter: no outer write
    const all = build(s), nl = all.indexOf("\n") + 1;
    // One parameter when both views are of d1: two non-const references to d1 at the call would be
    // refused by the call rule, which is not what is tested here.
    const one = count(s) === 1 || s.data === "overlap";
    const pty = s.t === "char" ? "std::string &" : `std::vector<${s.t}> &`;
    const helper = `${contTy(s)} mkO(${one ? `${pty}d1` : `${pty}d1, ${pty}d3`}) {\n${all.slice(nl)}  return o;\n}\n`;
    const test = `void test() {\n${all.slice(0, nl)}  ${contTy(s)} o = mkO(${one ? "d1" : "d1, d3"});\n  int sink = 0;\n${b}  (void)sink;\n}\n`;
    const o = oracle(s);
    out.push({ id: `nested-returned/${s.rc ?? s.cont}/${tail(s)}`, src: HEADER + helper + test + MAIN, expect: o.expect, why: o.why, shape: `returned/${s.rc ?? s.cont}`, dim: "returned" });
  }
}

// loop: the borrow is taken in one iteration and used in the next, with the write between (a copy
// of the inner view, or a span of the element's children, kept in a variable declared before the
// loop); and views pushed into a vector across iterations, used after the loop. The model is
// straight-line, so the loop is unrolled twice.
function loopPrograms(out: NestedProg[]) {
  const loops: Record<string, (it: string) => string> = {
    for: (it) => `  for (int i = 0; i < 2; i++) {\n${it}  }\n`,
    while: (it) => `  int i = 0;\n  while (i < 2) {\n${it}    i++;\n  }\n`,
    rangefor: (it) => `  const std::array<int, 2> idx{0, 1};\n  for (int i : idx) {\n${it}  }\n`,
  };
  for (const s of localShapes(["vector", "array", "optional"], ["span", "sv", "iter"], ["index"], ALL_WRITES))
    for (const [lk, loop] of Object.entries(loops)) {
      const w = writeStmt(s);
      if (w === null) continue;
      const el = tgtIndex(s, innerAt(s, 0));
      const heldTy = s.child ? "std::span<Node>" : xty(s);
      const take = s.child ? `held = std::span<Node>(${el}.children);` : `held = ${innerAt(s, 0)};`;
      const use = s.child ? "held[0].value" : val(s, tgtIndex(s, "held"));
      const it = `    if (i == 1) sink += ${use};\n    ${take}\n    ${w}\n`;
      const src = HEADER + `void test() {\n${build(s)}  int sink = 0;\n  ${heldTy} held;\n${loop(it)}  (void)sink;\n}\n` + MAIN;
      // Iteration 1: take, write. Iteration 2: use, take, write.
      const p = program(s);
      const o = judge({ caller: [...p.pre, ...p.body, ...p.body.slice(0, -1)] });
      out.push({ id: `nested-loop/carried-${lk}/${s.cont}/${tail(s)}`, src, expect: o.expect, why: o.why, shape: `loop/carried-${lk}`, dim: "loop" });
    }
  // Views pushed across iterations: iteration 1 pushes a view of d1, iteration 2 one of d1 again
  // (overlap) or d3, each followed by the write; a borrow through keep[0] is used after the loop.
  for (const s of localShapes(["vector"], ["span", "sv", "iter"], ["index"], ["none", "same", "target", "target-indep"])) {
    const second = s.data === "overlap" ? "d1" : "d3";
    const w = { none: "", same: realloc(s, "keep.back()"), target: reallocTarget(s, "d1"), "target-indep": reallocTarget(s, "d2") }[s.write as "none"];
    const ch = s.child ? ".children[0]" : "";
    const src =
      HEADER +
      `void test() {\n${build(s).split("\n")[0]}\n  int sink = 0;\n  std::vector<${xty(s)}> keep;\n  for (int i = 0; i < 2; i++) {\n    if (i == 0) keep.push_back(${mkX(s, "d1")});\n    else keep.push_back(${mkX(s, second)});\n    ${w}\n  }\n  auto &x = ${tgtIndex(s, "keep[0]")}${ch};\n  sink += ${val(s, "x")};\n  (void)sink;\n}\n` +
      MAIN;
    const k = KIND(s.inner, s.t);
    const ws: Ins[] =
      s.write === "same" ? [{ modify: { held: "keep", ops: ["thru", ...(s.t === "Node" ? [FC] : [])] } }]
      : s.write === "target" ? [{ modify: { place: "d1", ops: [] } }]
      : s.write === "target-indep" ? [{ modify: { place: "d2", ops: [] } }]
      : [];
    const is: Ins[] = [
      { bor: "v0", e: { place: "d1", ops: ["own"] } }, { multi: "keep", es: [["v0", k]] }, ...ws,
      { bor: "v1", e: { place: second, ops: ["own"] } }, { multi: "keep", es: [["v0", k], ["v1", k]] }, ...ws,
      { bor: "x", e: { held: "keep", ops: ["thru", ...(s.child ? [FC, "own"] as Op[] : [])] } }, { use: "x" },
    ];
    const o = judge({ caller: is });
    out.push({ id: `nested-loop/push/${tail(s)}`, src, expect: o.expect, why: o.why, shape: "loop/push", dim: "loop" });
  }
}

// ranges: a borrow taken through a range adaptor over the container of views. The model has no
// adaptors, so these are not modeled: every one the compiler accepts is run under ASan. views::chunk
// is missing from some libc++ versions; plain C++ rejects those and they count as invalid.
const RANGES: Record<string, (s: Shape) => { pre: string; x: string }> = {
  subrange: () => ({ pre: "  auto r = std::ranges::subrange(o.begin(), o.end());\n", x: "(*r.begin())[0]" }),
  join: () => ({ pre: "  auto r = o | std::views::join;\n", x: "(*r.begin())" }),
  zip: () => ({ pre: "  auto r = std::views::zip(o[0], o[1]);\n", x: "std::get<0>(*r.begin())" }),
  transform: (s) => ({ pre: `  int k = 0;\n  auto r = o | std::views::transform([&k](std::span<${s.t}> s) -> ${s.t} & { return s[k]; });\n`, x: "(*r.begin())" }),
  chunk: () => ({ pre: "  auto r = o | std::views::chunk(1);\n", x: "(*r.begin())[0][0]" }),
};
function rangesPrograms(out: NestedProg[]) {
  for (const s of localShapes(["vector"], ["span"], ["index"], ALL_WRITES))
    for (const [rk, mk] of Object.entries(RANGES)) {
      const { pre, x } = mk(s);
      const src = HEADER + `void test() {\n${build(s)}  int sink = 0;\n${pre}  auto &x = ${x}${s.child ? ".children[0]" : ""};\n  ${writeStmt(s)}\n  sink += ${val(s, "x")};\n  (void)sink;\n}\n` + MAIN;
      out.push({ id: `nested-ranges/${rk}/${tail(s)}`, src, expect: "accept", why: `not modeled: ranges ${rk}`, shape: `ranges/${rk}`, nm: `ranges: views through std::ranges ${rk}`, dim: "ranges" });
    }
}

// Self-test of the transcription on theorems of Holes.lean, so a slip in `hit` or `ov` shows here
// rather than as a wrong expected verdict. Each line is `theorem name : check cap [...] = expected`.
export function selfTest() {
  const pl = (b: string, ops: Op[] = []): Ex => ({ place: b, ops });
  const wk = { mutable: true, owns: true }, ck = { mutable: false, owns: true }, tk = { mutable: true, owns: false };
  const cases: [string, Ins[], boolean][] = [
    ["elem_then_push", [{ bor: "0", e: pl("v", ["own"]) }, { modify: pl("v") }, { use: "0" }], false],
    ["elem_no_push", [{ bor: "0", e: pl("v", ["own"]) }, { use: "0" }], true],
    ["field_elem_other", [{ bor: "0", e: pl("s", ["fld1", "own"]) }, { modify: pl("s", ["fld2"]) }, { use: "0" }], true],
    ["nested_push", [{ bor: "0", e: pl("vv", ["own", "own"]) }, { modify: pl("vv", ["own"]) }, { use: "0" }], false],
    ["method_then_field", [{ bor: "0", e: pl("s", ["call"]) }, { modify: pl("s", ["fld3"]) }, { use: "0" }], false],
    ["iter_from_view", [{ bor: "0", e: pl("v", ["own"]) }, { bor: "1", e: { held: "0", ops: ["thru"] } }, { modify: pl("v") }, { use: "1" }], false],
    ["whole_then_push", [{ bor: "0", e: pl("v") }, { modify: pl("v") }, { use: "0" }], true],
    ["capped", [{ bor: "0", e: pl("s", ["fld0", "fld1", "fld2", "fld3", "fld4"]) }, { modify: pl("s", ["fld0", "fld1", "fld2", "fld3"]) }, { use: "0" }], false],
    ["rows", [{ bor: "0", e: pl("vv", ["own"]) }, { modify: pl("vv", ["own"]) }, { use: "0" }], true],
    ["range_rows", [{ bor: "0", e: pl("vv", ["own"]) }, { bor: "1", e: pl("vv", ["own"]) }, { modify: { held: "0", ops: ["thru"] } }, { use: "1" }], true],
    ["range_rows_inner", [{ bor: "0", e: pl("vv", ["own"]) }, { bor: "1", e: pl("vv", ["own", "own"]) }, { modify: { held: "0", ops: ["thru"] } }, { use: "1" }], false],
  ];
  const views = (k: Kind, second: Ex): Ins[] => [{ bor: "1", e: pl("roots", ["own"]) }, { bor: "2", e: second }, { multi: "0", es: [["1", k], ["2", k]] }];
  const nested = (k: Kind) => views(k, pl("roots", ["own", "fld3", "own"]));
  cases.push(
    ["nested_views_rule", nested(wk), false],
    ["disjoint_views", views(wk, pl("others", ["own"])), true],
    ["const_views", nested(ck), true],
    ["int_views", nested(tk), true],
    ["visit_accepted", [{ bor: "0", e: pl("pv", ["own", "thru"]) }, { modify: pl("pv", ["own", "thru", "fld3"]) }, { use: "0" }], true],
  );
  const bad = cases.filter(([, is, want]) => (check(is) < 0) !== want).map(([n]) => n);
  if (bad.length) throw new Error(`nested: the oracle disagrees with Holes.lean on ${bad.join(", ")}`);
  return cases.length;
}
