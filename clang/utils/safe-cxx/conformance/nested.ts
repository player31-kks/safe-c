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
type Shape = { level: 2 | 3; mid?: "vector" | "span"; mode: Mode; cont: Cont; inner: Inner; t: T; form: Form; child: boolean; write: Write; data: Data };

const INNER_T: Record<Inner, T[]> = { span: ["Node", "int"], sv: ["char"], iter: ["Node", "int"], vcspan: ["Node", "int"], vcstr: ["char"] };
const VIEW_CLASS = new Set<string>(["vcspan", "vcstr", "vc"]);
// What a write through each inner element kind may do (Defs.lean ElemKind): span<T> and a vector
// iterator can write; a string_view cannot. owns: what it points to may own memory (Node).
const KIND = (inner: Inner, t: T): Kind => ({ mutable: inner !== "sv", owns: t === "Node" });

export const NESTED_INCLUDES = ["array", "optional", "span", "string", "string_view", "vector"].map((h) => `#include <${h}>\n`).join("");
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
template <class E> class [[gsl::Pointer]] OV { std::span<E> s_; public: explicit OV(std::span<E> s) : s_(s) {} std::span<E> get() const { return s_; } };
`;
const MAIN = `#ifdef BODY\nint main() { test(); return 0; }\n#endif\n`;

const xty = (s: Shape) =>
  ({ span: `std::span<${s.t}>`, sv: "std::string_view", iter: `std::vector<${s.t}>::iterator`, vcspan: `VSp<${s.t}>`, vcstr: "VStr" })[s.inner];
const mkX = (s: Shape, d: string) =>
  ({ span: `std::span<${s.t}>(${d})`, sv: `std::string_view(${d})`, iter: `${d}.begin()`, vcspan: `VSp<${s.t}>(std::span<${s.t}>(${d}))`, vcstr: `VStr(${d})` })[s.inner];
const emptyX = (s: Shape) =>
  ({ span: `std::span<${s.t}>()`, sv: "std::string_view()", iter: `std::vector<${s.t}>::iterator()`, vcspan: `VSp<${s.t}>(std::span<${s.t}>())`, vcstr: null })[s.inner];
const midTy = (s: Shape) => (s.mid === "vector" ? `std::vector<${xty(s)}>` : `std::span<${xty(s)}>`);
// The element type of the outer container, and how many elements it holds.
const ety = (s: Shape) => (s.level === 2 ? xty(s) : midTy(s));
const count = (s: Shape) => (s.level === 3 || s.cont === "optional" ? 1 : 2);
const contTy = (s: Shape) => {
  const e = ety(s);
  return { vector: `std::vector<${e}>`, span: `std::span<${e}>`, array: `std::array<${e}, ${count(s)}>`, optional: `std::optional<${e}>`, vc: `OV<${e}>` }[s.cont];
};
const paramTy = (s: Shape) => (s.mode === "val" ? contTy(s) : s.mode === "cref" ? `const ${contTy(s)} &` : `${contTy(s)} &`);

// Data and the container `o`, built in test().
function build(s: Shape) {
  const data =
    s.t === "char"
      ? `  std::string d1(40, 'a'), d2(40, 'b'), d3(40, 'c');\n`
      : `  std::vector<${s.t}> d1 = ${s.t === "Node" ? "mk()" : "std::vector<int>(4, 1)"}, d2 = d1, d3 = d1;\n`;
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
    optional: `  std::optional<${e}> o(${elems[0]});\n`,
    span: `  std::vector<${e}> c;\n${pushes("c")}  std::span<${e}> o(c);\n`,
    vc: `  std::vector<${e}> c;\n${pushes("c")}  OV<${e}> o{std::span<${e}>(c)};\n`,
  }[s.cont];
  return data + pre + o;
}

// Expressions inside the function that holds `o`.
const outerAt = (s: Shape, i: number) => (s.cont === "optional" ? "(*o)" : s.cont === "vc" ? `o.get()[${i}]` : `o[${i}]`);
const outerFront = (s: Shape) => (s.cont === "optional" ? "o.value()" : s.cont === "vc" ? "o.get().front()" : "o.front()");
// The inner element i (a view), by index.
const innerAt = (s: Shape, i: number) => (s.level === 2 ? outerAt(s, i) : `${outerAt(s, 0)}[${i}]`);
// Target element 0 through an inner element.
const tgtIndex = (s: Shape, x: string) => (s.inner === "iter" ? `(*${x})` : VIEW_CLASS.has(s.inner) ? `${x}.get()[0]` : `${x}[0]`);
const tgtFront = (s: Shape, x: string) => (s.inner === "iter" ? `(*${x})` : VIEW_CLASS.has(s.inner) ? `${x}.get().front()` : `${x}.front()`);
const val = (s: Shape, x: string) => (s.t === "Node" ? `${x}.value` : x);
function realloc(s: Shape, x: string): string {
  if (s.t === "Node") return `${tgtIndex(s, x)}.children.assign(100, Node{});`;
  if (s.t === "int") return `${tgtIndex(s, x)} = 5;`;
  return s.inner === "vcstr" ? `${x}.get().append(1000, 'x');` : `${tgtIndex(s, x)} = 'x';`;
}
const reallocTarget = (s: Shape, d: string) => (s.t === "Node" ? `${d}.assign(100, Node{});` : s.t === "int" ? `${d}.assign(100, 7);` : `${d}.append(1000, 'x');`);

function writeStmt(s: Shape): string | null {
  if (s.write === "none") return "";
  if (s.write === "same") return realloc(s, innerAt(s, 0));
  if (s.write === "other") return realloc(s, innerAt(s, 1));
  if (s.write === "target") return reallocTarget(s, "d1");
  if (s.write === "target-other") return reallocTarget(s, "d3");
  if (s.write === "target-indep") return reallocTarget(s, "d2");
  // outer: change the outermost container itself.
  const n = count(s) - 1;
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
function program(s: Shape): { caller: Ins[]; callee?: Ins[] } {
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
  return s.mode === "local" ? { caller: [...caller, ...body] } : { caller, callee: body };
}

export type NestedProg = { id: string; src: string; expect: "accept" | "refuse"; why: string; ban?: string; shape: string; nm?: string };

function oracle(s: Shape): { expect: "accept" | "refuse"; why: string } {
  const p = program(s);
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
      notModeledList.push({ id, src, expect: "accept", why: `not modeled: ${nm}`, shape, nm });
      continue;
    }
    const o = oracle(s);
    // A parameter that is a non-const reference to a view is refused by its own rule (README).
    const ban = s.mode === "ref" && s.cont === "span" ? "non-const-ref-to-view" : undefined;
    progs.push({ id, src, expect: ban ? "refuse" : o.expect, why: ban ? `banned:${ban} (model: ${o.why})` : o.why, ban, shape });
  }
  return { progs, notModeled: notModeledList };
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
  const baxter = (k: Kind) => views(k, pl("roots", ["own", "fld3", "own"]));
  cases.push(
    ["baxter_views_rule", baxter(wk), false],
    ["disjoint_views", views(wk, pl("others", ["own"])), true],
    ["const_views", baxter(ck), true],
    ["int_views", baxter(tk), true],
    ["visit_accepted", [{ bor: "0", e: pl("pv", ["own", "thru"]) }, { modify: pl("pv", ["own", "thru", "fld3"]) }, { use: "0" }], true],
  );
  const bad = cases.filter(([, is, want]) => (check(is) < 0) !== want).map(([n]) => n);
  if (bad.length) throw new Error(`nested: the oracle disagrees with Holes.lean on ${bad.join(", ")}`);
  return cases.length;
}
