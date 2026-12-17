// Family libmembers for gen.ts: every public member of 18 library classes, read from the AST of an
// instantiation, called while a borrow into the object is live; the expected verdict is what the
// standard says the call does to the borrow (a short rule table below). See README.md.
import { readFileSync, writeFileSync } from "node:fs";

// id, header, instantiated type, AST record name, first template argument as the dump spells it.
const CLASSES: [string, string, string, string, string | null][] = [
  ["vector", "vector", "std::vector<std::string>", "vector", "std::string"],
  ["string", "string", "std::string", "basic_string", "char"],
  ["deque", "deque", "std::deque<std::string>", "deque", "std::string"],
  ["list", "list", "std::list<std::string>", "list", "std::string"],
  ["forward_list", "forward_list", "std::forward_list<std::string>", "forward_list", "std::string"],
  ["map", "map", "std::map<std::string, std::string>", "map", "std::string"],
  ["set", "set", "std::set<std::string>", "set", "std::string"],
  ["unordered_map", "unordered_map", "std::unordered_map<std::string, std::string>", "unordered_map", "std::string"],
  ["unordered_set", "unordered_set", "std::unordered_set<std::string>", "unordered_set", "std::string"],
  ["array", "array", "std::array<std::string, 4>", "array", "std::string"],
  ["span", "span", "std::span<std::string>", "span", "std::string"],
  ["string_view", "string_view", "std::string_view", "basic_string_view", "char"],
  ["optional", "optional", "std::optional<std::string>", "optional", "std::string"],
  ["variant", "variant", "std::variant<std::string, int>", "variant", null],
  ["unique_ptr", "memory", "std::unique_ptr<std::string>", "unique_ptr", "std::string"],
  ["shared_ptr", "memory", "std::shared_ptr<std::string>", "shared_ptr", "std::string"],
  ["function", "functional", "std::function<int(int)>", "function", null],
  ["any", "any", "std::any", "any", null],
];

// One snapshot row per public callable member: [name, parameter types, flags ("c" const, "&"/"&&"
// ref-qualifier), return kind]. Constructors, destructors and reserved (__) names are left out.
export type Row = [string, string[], string, string];
type Member = { name: string; sig: string; isConst: boolean; refq: string; retKind: string; params: { type: string }[] };

function retKind(ret: string, des: string | undefined, self: string): string {
  const t = ret.replace(/\s+/g, " ").trim();
  const d = (des ?? t).replace(/\s+/g, " ");
  if (t === "void") return "void";
  if (/\b(reverse_iterator|const_reverse_iterator)\b/.test(t)) return "iterator";
  if (/^pair<\s*(const_)?iterator\s*,\s*(const_)?iterator\s*>$/.test(t)) return "iterator-pair";
  if (/^pair<\s*iterator\s*,\s*bool\s*>$/.test(t) || /^insert_return_type$/.test(t)) return "iterator-bool";
  if (/^(const_)?(local_)?iterator$/.test(t) || /__wrap_iter|_iterator</.test(d)) return "iterator";
  if (/&\s*$/.test(t)) return t.replace(/^const /, "").startsWith(self) ? "self-ref" : "reference";
  if (/\*\s*$/.test(t) || /^(const_)?pointer$/.test(t) || /\*$/.test(d)) return "pointer";
  if (/string_view|span</.test(t + d)) return "view";
  return "value";
}

// For each class: a TU that forces the instantiation with sizeof (which instantiates every member
// declaration), a full JSON AST dump, and the public members of the matching specialization.
// Throws if a class is not found or yields no members, so a dump format change cannot pass quietly.
export async function extractLibMembers(cxx: string, sysroot: string[], dir: string): Promise<Record<string, Row[]>> {
  const out: Record<string, Row[]> = {};
  for (const [id, hdr, ty, rec, arg0] of CLASSES) {
    const tu = `${dir}/libmembers-${id}.cpp`;
    writeFileSync(tu, `#include <${hdr}>\n#include <string>\nstatic_assert(sizeof(${ty}) > 0);\n`);
    const p = Bun.spawnSync([cxx, "-std=c++23", ...sysroot, "-fsyntax-only", "-Xclang", "-ast-dump=json", tu], { maxBuffer: 4e9 } as any);
    if (p.exitCode !== 0) throw new Error(`libmembers: AST dump of ${ty} failed:\n${p.stderr.toString().slice(0, 800)}`);
    const ast = JSON.parse(p.stdout.toString());
    let found: any = null;
    const walk = (n: any) => {
      if (found) return;
      if (n.kind === "ClassTemplateSpecializationDecl" && n.name === rec && (n.inner?.length ?? 0) > 5) {
        const a = n.inner.find((x: any) => x.kind === "TemplateArgument");
        if (arg0 === null || a?.type?.qualType === arg0) { found = n; return; }
      }
      if (rec === "any" && n.kind === "CXXRecordDecl" && n.name === rec && n.completeDefinition) { found = n; return; }
      for (const c of n.inner ?? []) walk(c);
    };
    walk(ast);
    if (!found) throw new Error(`libmembers: no instantiation of ${ty} in the AST dump`);
    let access = found.tagUsed === "class" ? "private" : "public";
    const rows: Row[] = [];
    for (const m of found.inner ?? []) {
      if (m.kind === "AccessSpecDecl") { access = m.access; continue; }
      if (access !== "public") continue;
      const f = m.kind === "FunctionTemplateDecl" ? m.inner?.find((x: any) => /^CXX(Method|Conversion)Decl$/.test(x.kind)) : m;
      if (!f || !/^CXX(Method|Conversion)Decl$/.test(f.kind) || f.isImplicit || f.explicitlyDeleted || f.name.startsWith("__")) continue;
      const qt: string = f.type.qualType, des: string | undefined = f.type.desugaredQualType;
      const tail = qt.slice(qt.lastIndexOf(")") + 1);
      const flags = (/^\s*const\b/.test(tail) ? "c" : "") + (/&&/.test(tail) ? "&&" : /&/.test(tail) ? "&" : "");
      const params = (f.inner ?? []).filter((x: any) => x.kind === "ParmVarDecl").map((x: any) => x.type.qualType.replace(/\s+/g, " "));
      rows.push([f.name, params, flags, retKind(qt.slice(0, qt.indexOf("(")).trim(), des?.slice(0, des.indexOf("(")).trim(), rec)]);
    }
    if (!rows.length) throw new Error(`libmembers: ${ty} has no public members in the dump; the parser no longer matches`);
    out[id] = rows;
  }
  return out;
}
export const writeSnapshot = (path: string, api: Record<string, Row[]>) =>
  writeFileSync(path, "{\n" + Object.entries(api).map(([k, rs]) => ` ${JSON.stringify(k)}: [\n` + rs.map((r) => `  ${JSON.stringify(r)}`).join(",\n") + "\n ]").join(",\n") + "\n}\n");
const toMember = ([name, params, flags, rk]: Row): Member => ({ name, sig: `${name}(${params.join(", ")})`, isConst: flags.startsWith("c"), refq: flags.replace("c", ""), retKind: rk, params: params.map((type) => ({ type })) });

// ---------------------------------------------------------------------------------------------
// How to build a container and take borrows (hand-written construction table).
// pos: which element the borrow reads (the first, or the last).
type Borrow = { decl: string; use: string; pos: "front" | "back" | "self"; via: "ref" | "ptr" | "iter" | "view" | "loop" };
type Spec = {
  ty: string; cat: string; elemRef?: string; refExpr?: string;
  setup: string; // declares c
  args: string; // declares other, src, k0 (may read c)
  newVal: string; // a new element value
  borrows: Record<string, Borrow>;
  owns: boolean; // a size argument of 100 is meaningful (grows the container)
};
const STR4 = "{S('a'), S('b'), S('c'), S('d')}";
const vecSrc = "std::vector<std::string> src(100, S('s'));";
const seqBorrows = (front: boolean, back: boolean, data: boolean, span: boolean): Record<string, Borrow> => ({
  ...(front ? { ref: { decl: "const std::string& b = c.front();", use: "b[0]", pos: "front", via: "ref" } } : { ref: { decl: "const std::string& b = *c.begin();", use: "b[0]", pos: "front", via: "ref" } }),
  ...(back ? { back: { decl: "const std::string& b = c.back();", use: "b[0]", pos: "back", via: "ref" } } : {}),
  ...(data ? { ptr: { decl: "const std::string* b = c.data();", use: "(*b)[0]", pos: "front", via: "ptr" } } : {}),
  iter: { decl: "auto b = c.begin();", use: "(*b)[0]", pos: "front", via: "iter" },
  loop: { decl: "for (const std::string& b : c) {", use: "b[0]", pos: "front", via: "loop" },
  ...(span ? { view: { decl: "std::span<const std::string> b(c);", use: "b[0][0]", pos: "front", via: "view" } } : {}),
});
// Iterators of node containers are banned outright (the controls show it): borrow through at() and range-for.
const mapBorrows: Record<string, Borrow> = {
  ref: { decl: "const std::string& b = c.at(S('a'));", use: "b[0]", pos: "front", via: "ref" },
  loop: { decl: "for (const auto& b : c) {", use: "b.second[0]", pos: "front", via: "loop" },
};
const setBorrows: Record<string, Borrow> = {
  loop: { decl: "for (const std::string& b : c) {", use: "b[0]", pos: "front", via: "loop" },
};
const fillBuckets = (emp: string) => `for (char ch = 'e'; c.size() < c.bucket_count(); ch++) c.${emp};`;
const elemBorrows = (deref: string, ptr: string): Record<string, Borrow> => ({
  ref: { decl: `const std::string& b = ${deref};`, use: "b[0]", pos: "front", via: "ref" },
  ptr: { decl: `const std::string* b = ${ptr};`, use: "(*b)[0]", pos: "front", via: "ptr" },
  view: { decl: `std::string_view b = ${deref};`, use: "b[0]", pos: "front", via: "view" },
});
const SPECS: Record<string, Spec> = {
  vector: { ty: "std::vector<std::string>", cat: "vector", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::vector<std::string> c${STR4}; c.shrink_to_fit();`, args: `std::vector<std::string> other(100, S('o')); ${vecSrc} std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, true, true, true), owns: true },
  deque: { ty: "std::deque<std::string>", cat: "deque", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::deque<std::string> c${STR4};`, args: `std::deque<std::string> other(100, S('o')); ${vecSrc} std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, true, false, false), owns: true },
  list: { ty: "std::list<std::string>", cat: "list", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::list<std::string> c${STR4};`, args: `std::list<std::string> other(100, S('o')); ${vecSrc} std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, true, false, false), owns: true },
  forward_list: { ty: "std::forward_list<std::string>", cat: "list", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::forward_list<std::string> c${STR4};`, args: `std::forward_list<std::string> other(100, S('o')); ${vecSrc} std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, false, false, false), owns: true },
  map: { ty: "std::map<std::string, std::string>", cat: "map", elemRef: "const std::string&", refExpr: "c.at(S('a'))", setup: `std::map<std::string, std::string> c{{S('a'), S('A')}, {S('b'), S('B')}, {S('c'), S('C')}, {S('d'), S('D')}};`, args: `std::map<std::string, std::string> other; for (char ch = 'e'; ch < 'z'; ch++) other.emplace(S(ch), S(ch)); std::vector<std::pair<std::string, std::string>> src; for (char ch = 'e'; ch < 'z'; ch++) src.emplace_back(S(ch), S(ch)); std::string k0 = S('a');`, newVal: "std::pair<const std::string, std::string>(S('n'), S('N'))", borrows: mapBorrows, owns: true },
  set: { ty: "std::set<std::string>", cat: "map", setup: `std::set<std::string> c${STR4};`, args: `std::set<std::string> other; for (char ch = 'e'; ch < 'z'; ch++) other.insert(S(ch)); std::vector<std::string> src; for (char ch = 'e'; ch < 'z'; ch++) src.push_back(S(ch)); std::string k0 = S('a');`, newVal: "S('n')", borrows: setBorrows, owns: true },
  unordered_map: { ty: "std::unordered_map<std::string, std::string>", cat: "unordered", elemRef: "const std::string&", refExpr: "c.at(S('a'))", setup: `std::unordered_map<std::string, std::string> c{{S('a'), S('A')}, {S('b'), S('B')}, {S('c'), S('C')}, {S('d'), S('D')}}; ${fillBuckets("emplace(S(ch), S(ch))")}`, args: `std::unordered_map<std::string, std::string> other; for (char ch = 'e'; ch < 'z'; ch++) other.emplace(S(ch), S(ch)); std::vector<std::pair<std::string, std::string>> src; for (char ch = 'E'; ch < 'Z'; ch++) src.emplace_back(S(ch), S(ch)); std::string k0 = S('a');`, newVal: "std::pair<const std::string, std::string>(S('n'), S('N'))", borrows: mapBorrows, owns: true },
  unordered_set: { ty: "std::unordered_set<std::string>", cat: "unordered", setup: `std::unordered_set<std::string> c${STR4}; ${fillBuckets("insert(S(ch))")}`, args: `std::unordered_set<std::string> other; for (char ch = 'e'; ch < 'z'; ch++) other.insert(S(ch)); std::vector<std::string> src; for (char ch = 'E'; ch < 'Z'; ch++) src.push_back(S(ch)); std::string k0 = S('a');`, newVal: "S('n')", borrows: setBorrows, owns: true },
  array: { ty: "std::array<std::string, 4>", cat: "array", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::array<std::string, 4> c${STR4};`, args: `std::array<std::string, 4> other{S('o'), S('p'), S('q'), S('r')}; std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, true, true, true), owns: false },
  span: { ty: "std::span<std::string>", cat: "view", elemRef: "const std::string&", refExpr: "c.front()", setup: `std::vector<std::string> st${STR4}; std::span<std::string> c(st);`, args: `std::vector<std::string> ost(100, S('o')); std::span<std::string> other(ost); std::string k0 = c.front();`, newVal: "S('n')", borrows: seqBorrows(true, true, true, true), owns: false },
  string: { ty: "std::string", cat: "string", elemRef: "const char&", refExpr: "c.front()", setup: "std::string c(40, 'x'); c.shrink_to_fit();", args: "std::string other(100, 'o'); std::string src(100, 's'); char buf[256] = {}; std::string k0 = c;", newVal: "'n'", owns: true, borrows: {
    ref: { decl: "const char& b = c.front();", use: "b", pos: "front", via: "ref" },
    back: { decl: "const char& b = c.back();", use: "b", pos: "back", via: "ref" },
    ptr: { decl: "const char* b = c.data();", use: "*b", pos: "front", via: "ptr" },
    iter: { decl: "auto b = c.begin();", use: "*b", pos: "front", via: "iter" },
    loop: { decl: "for (const char& b : c) {", use: "b", pos: "front", via: "loop" },
    view: { decl: "std::string_view b = c;", use: "b[0]", pos: "front", via: "view" },
  } },
  string_view: { ty: "std::string_view", cat: "view", elemRef: "const char&", refExpr: "c.front()", setup: "std::string st(40, 'x'); std::string_view c(st);", args: "std::string_view other(\"other string\"); std::string src(100, 's'); char buf[256] = {}; std::string k0(c);", newVal: "'n'", owns: false, borrows: {
    ref: { decl: "const char& b = c.front();", use: "b", pos: "front", via: "ref" },
    back: { decl: "const char& b = c.back();", use: "b", pos: "back", via: "ref" },
    ptr: { decl: "const char* b = c.data();", use: "*b", pos: "front", via: "ptr" },
    iter: { decl: "auto b = c.begin();", use: "*b", pos: "front", via: "iter" },
    loop: { decl: "for (const char& b : c) {", use: "b", pos: "front", via: "loop" },
  } },
  optional: { ty: "std::optional<std::string>", cat: "holder", elemRef: "const std::string&", refExpr: "*c", setup: "std::optional<std::string> c(S('a'));", args: "std::optional<std::string> other(S('o')); std::string k0 = S('k');", newVal: "S('n')", owns: false, borrows: elemBorrows("*c", "&*c") },
  variant: { ty: "std::variant<std::string, int>", cat: "holder", elemRef: "const std::string&", refExpr: "std::get<0>(c)", setup: "std::variant<std::string, int> c(S('a'));", args: "std::variant<std::string, int> other(S('o')); std::string k0 = S('k');", newVal: "S('n')", owns: false, borrows: elemBorrows("std::get<0>(c)", "std::get_if<0>(&c)") },
  unique_ptr: { ty: "std::unique_ptr<std::string>", cat: "holder", elemRef: "const std::string&", refExpr: "*c", setup: "std::unique_ptr<std::string> c = std::make_unique<std::string>(S('a'));", args: "std::unique_ptr<std::string> other = std::make_unique<std::string>(S('o')); std::string k0 = S('k');", newVal: "S('n')", owns: false, borrows: elemBorrows("*c", "c.get()") },
  shared_ptr: { ty: "std::shared_ptr<std::string>", cat: "holder", elemRef: "const std::string&", refExpr: "*c", setup: "std::shared_ptr<std::string> c = std::make_shared<std::string>(S('a'));", args: "std::shared_ptr<std::string> other = std::make_shared<std::string>(S('o')); std::string k0 = S('k');", newVal: "S('n')", owns: false, borrows: elemBorrows("*c", "c.get()") },
  any: { ty: "std::any", cat: "holder", setup: "std::any c = S('a');", args: "std::any other = S('o'); std::string k0 = S('k');", newVal: "S('n')", owns: false, borrows: {
    ptr: { decl: "const std::string* b = std::any_cast<std::string>(&c);", use: "(*b)[0]", pos: "front", via: "ptr" },
    view: { decl: "std::string_view b = *std::any_cast<std::string>(&c);", use: "b[0]", pos: "front", via: "view" },
  } },
  // Nothing inside a std::function is reachable from outside; the borrow is the object itself.
  function: { ty: "std::function<int(int)>", cat: "function", setup: "std::function<int(int)> c = [s = S('a')](int x) { return x + s[0]; };", args: "std::function<int(int)> other = [](int x) { return x; }; std::string k0 = S('k');", newVal: "[](int x) { return x; }", owns: false, borrows: {
    self: { decl: "const std::function<int(int)>& b = c;", use: "char(b ? b(1) : 0)", pos: "self", via: "ref" },
  } },
};

// ---------------------------------------------------------------------------------------------
// Arguments per parameter kind (hand-written construction table). `null` = cannot construct.
// Returns the argument text; position iterators are c.begin() or, after a container argument,
// that container's iterators. A run of two iterator parameters is begin/end of one range.
function selfSpellings(id: string, sp: Spec) {
  const t = sp.ty.replace(/^std::/, "");
  const s = new Set([t, sp.ty, t.replace("int(int)", "int (int)")]);
  if (id === "string") s.add("std::string");
  if (id === "string_view") s.add("std::string_view");
  return s;
}
type ArgOut = { text: string[]; pos?: string; note?: string } | { skip: string };
function buildArgs(id: string, sp: Spec, m: any, big: boolean): ArgOut {
  const self = selfSpellings(id, sp);
  const out: string[] = [];
  let posNote: string | undefined;
  let rangeOf = "c";
  const ps: string[] = m.params.map((p: any) => p.type.replace(/\s+/g, " ").replace(/ _Nonnull/g, "").trim());
  const isMapLike = id === "map" || id === "unordered_map";
  for (let i = 0; i < ps.length; i++) {
    const t = ps[i];
    const bare = t.replace(/^const /, "").replace(/ ?&&?$/, "");
    const next = ps[i + 1];
    if (self.has(bare) || /^(map|set|multimap|multiset|unordered_map|unordered_set|unordered_multimap|unordered_multiset)<key_type/.test(bare)) {
      if (/^(multi|unordered_multi)/.test(bare)) return { skip: "multi container argument" };
      out.push(/&&$/.test(t) ? "std::move(other)" : "other");
      rangeOf = "other";
      continue;
    }
    if (/^(const_)?iterator$/.test(t) || /^(_InputIterator|_InputIter|_InpIter|_ForwardIterator|_BiIter|_RAIter)$/.test(t)) {
      const tmpl = /^_/.test(t);
      const base = tmpl ? "src" : rangeOf;
      if (next === t) {
        if (id === "forward_list" && !tmpl && base === "other") out.push(`${base}.before_begin()`, `${base}.end()`);
        else out.push(`${base}.begin()`, `${base}.end()`);
        posNote ??= base === "c" ? "all" : undefined;
        i++;
      } else {
        out.push(`${base}.begin()`);
        if (base === "c") posNote ??= "front";
      }
      continue;
    }
    switch (t) {
      case "size_type": case "difference_type": case "ptrdiff_t":
        out.push(big ? "100" : "2"); continue;
      case "const value_type &": case "value_type &&": case "const_reference": case "value_type": case "const std::string &": case "std::string &&":
        if (id === "string" || id === "string_view") { out.push(t === "value_type" ? "'n'" : t.includes("std::string") ? "src" : "'n'"); continue; }
        out.push(/^(remove|count|find|contains)$/.test(m.name) ? "k0" : sp.newVal); continue;
      case "char": out.push("'n'"); continue;
      case "const key_type &": case "key_type &&": case "const _K2 &": case "_Arg &&": out.push("k0"); continue;
      case "_Args &&...":
        if (m.name === "try_emplace") out.push("S('N')");
        else if (isMapLike) out.push("S('n')", "S('N')");
        else if (id === "string") out.push("'n'");
        else out.push("S('n')");
        continue;
      case "initializer_list<value_type>":
        out.push(isMapLike ? "{{S('n'), S('N')}, {S('m'), S('M')}}" : id === "string" ? "{'n', 'm'}" : "{S('n'), S('m')}"); continue;
      case "initializer_list<_Up>": out.push("{'n', 'm'}"); continue;
      case "_Range &&": out.push("src"); continue;
      case "const _Tp &": out.push(id === "string" ? "std::string_view(\"hello\")" : sp.newVal); continue;
      case "__self_view": case "std::string_view": out.push("std::string_view(\"he\")"); continue;
      case "const value_type *": case "const char *": out.push("\"hello\""); continue;
      case "value_type *": case "char *": out.push("buf"); continue;
      case "_Up &&": case "_Vp &&": case "_ValueType &&": out.push(sp.newVal); continue;
      case "_Pp &&": out.push("std::pair<std::string, std::string>(S('n'), S('N'))"); continue;
      case "_Fp &&": out.push("[](int x) { return x; }"); continue;
      case "int": out.push("1"); continue;
      case "_Func &&": out.push("[](auto&&...) { return std::optional<std::string>(); }"); continue;
      case "_Pred": case "_Predicate": out.push("[](const auto&) { return true; }"); continue;
      case "_BinaryPred": case "_BinaryPredicate": out.push("[](const auto&, const auto&) { return true; }"); continue;
      case "_Comp": case "_Compare": out.push("std::less<>()"); continue;
      case "_Op": out.push("[](char*, size_t n) { return n; }"); continue;
      case "float": out.push("0.25f"); continue;
      case "node_type &&": out.push(`other.extract(other.begin())`); continue;
      case "nullopt_t": out.push("std::nullopt"); continue;
      case "nullptr_t": out.push("nullptr"); continue;
      case "pointer": case "_Yp *": out.push("new std::string(S('n'))"); continue;
      case "const optional<_Up> &": case "optional<_Up> &&": out.push("std::optional<const char*>(\"hello\")"); continue;
      case "const shared_ptr<_Yp> &": case "const shared_ptr<_Up> &": out.push("other"); continue;
      case "shared_ptr<_Yp> &&": out.push("std::move(other)"); continue;
      case "const weak_ptr<_Up> &": out.push("std::weak_ptr<std::string>(other)"); continue;
      case "unique_ptr<_Yp, _Dp> &&": case "unique_ptr<_Up, _Ep> &&": out.push("std::make_unique<std::string>(S('n'))"); continue;
      case "const std::string_view &": out.push("other"); continue;
    }
    return { skip: `parameter type '${t}'` };
  }
  return { text: out, pos: posNote };
}

// ---------------------------------------------------------------------------------------------
// What the standard says the call does to the borrow (hand-written, short). "inv": the borrow is
// invalidated; "ok": it stays valid; "?": not decided by this table.
// Rules: [container.reqmts] (swap does not invalidate, except string), [sequence.reqmts] (assign
// invalidates all), [vector.modifiers]/[vector.capacity] (reallocation invalidates all; erase at or
// after the point), [deque.modifiers] (insert at an end: iterators only; erase at an end: erased
// only; elsewhere all), [list.modifiers]/[forwardlist.modifiers] and [associative.reqmts] (insert
// never; erase only erased), [unord.req] (rehash invalidates iterators, not references),
// [string.require]/4 (any non-const member except [] at data front back begin end rbegin rend),
// [optional]/[variant]/[unique.ptr]/[util.smartptr.shared] (destroying the held object).
type Std = { v: "inv" | "ok" | "?"; why: string };
const OBSERVERS = /^(operator\[\]|at|data|front|back|begin|end|rbegin|rend|cbegin|cend|crbegin|crend|find|lower_bound|upper_bound|equal_range|get|value|operator\*|operator->|has_value|operator bool|size|empty|max_size|capacity|count|contains|bucket_count|bucket|bucket_size|begin|load_factor|hash_function|key_eq|key_comp|value_comp|get_allocator|get_deleter|use_count|owner_before|owner_hash|owner_equal|index|valueless_by_exception|type|target|target_type|operator\(\)|max_bucket_count|max_load_factor)$/;
function stdRule(id: string, sp: Spec, m: any, a: { text: string[]; pos?: string }, b: Borrow, big: boolean): Std {
  const n = m.name as string;
  const insertish = /^(insert|emplace|emplace_hint|push_back|emplace_back|push_front|emplace_front|append_range|prepend_range|insert_range|try_emplace|insert_or_assign|operator\[\])$/.test(n);
  if (m.isConst) return { v: "ok", why: "const member" };
  if (sp.cat === "view") return { v: "ok", why: "a view's members never touch the viewed data" };
  if (sp.cat === "function") return { v: "ok", why: "the borrow is the object itself, which stays alive" };
  if (sp.cat === "string") {
    if (/^(operator\[\]|at|data|front|back|begin|end|rbegin|rend)$/.test(n)) return { v: "ok", why: "[string.require]/4 exception" };
    return { v: "inv", why: "[string.require]/4: non-const member" };
  }
  if (n === "swap") return sp.cat === "holder" && b.via === "view" ? { v: "inv", why: "swap changes the held string" } : sp.cat === "holder" && id !== "unique_ptr" && id !== "shared_ptr" ? { v: "inv", why: "swap exchanges held values" } : { v: "ok", why: "[container.reqmts]: swap keeps references" };
  if (/^(assign|assign_range|operator=|clear)$/.test(n) && sp.cat !== "holder") return { v: "inv", why: "assign/clear invalidates all" };
  if (sp.cat === "array") return OBSERVERS.test(n) ? { v: "ok", why: "observer" } : n === "fill" ? { v: "ok", why: "fill assigns values, elements stay" } : { v: "?", why: "array member" };
  const front = b.pos === "front";
  const erasedFront = a.pos === "all" || a.pos === "front";
  switch (sp.cat) {
    case "vector": {
      if (OBSERVERS.test(n)) return { v: "ok", why: "observer" };
      if (insertish) return { v: "inv", why: "[vector.modifiers]: size == capacity, reallocates" };
      if (n === "reserve") return big ? { v: "inv", why: "[vector.capacity]: reserve past capacity reallocates" } : { v: "ok", why: "[vector.capacity]: reserve below capacity does nothing" };
      if (n === "shrink_to_fit") return { v: "?", why: "may reallocate; size == capacity already" };
      if (n === "resize") return big ? { v: "inv", why: "grows past capacity" } : front ? { v: "ok", why: "shrink erases at the end" } : { v: "inv", why: "shrink erases the last" };
      if (n === "pop_back") return front ? { v: "ok", why: "erases the last" } : { v: "inv", why: "erases the last" };
      if (n === "erase") return { v: "inv", why: "[vector.modifiers]: at or after the point" };
      return { v: "?", why: "vector member" };
    }
    case "deque": {
      if (OBSERVERS.test(n)) return { v: "ok", why: "observer" };
      if (/^(push_back|emplace_back|push_front|emplace_front|append_range|prepend_range)$/.test(n)) return b.via === "iter" ? { v: "inv", why: "[deque.modifiers]: insert at an end invalidates iterators" } : { v: "ok", why: "[deque.modifiers]: insert at an end keeps references" };
      if (/^(insert|emplace|insert_range)$/.test(n)) return b.via === "iter" ? { v: "inv", why: "iterators" } : { v: "?", why: "insert at begin(): libc++ treats it as the front end" };
      if (n === "resize") return big ? (b.via === "iter" ? { v: "inv", why: "grow at end: iterators" } : { v: "ok", why: "grow at end keeps references" }) : front && b.via !== "iter" ? { v: "ok", why: "shrink erases at the end" } : { v: "inv", why: "shrink erases the last / iterators" };
      if (n === "pop_back") return front && b.via !== "iter" ? { v: "ok", why: "erases the last" } : { v: "inv", why: "erases the last" };
      if (n === "pop_front") return front ? { v: "inv", why: "erases the first" } : { v: "ok", why: "erases the first" };
      if (n === "shrink_to_fit") return { v: "inv", why: "[deque.capacity]: invalidates all" };
      if (n === "erase") return { v: "inv", why: "erases the first" };
      return { v: "?", why: "deque member" };
    }
    case "list": {
      if (OBSERVERS.test(n)) return { v: "ok", why: "observer" };
      if (insertish || /^(insert_after|emplace_after|insert_range_after|splice|splice_after|merge|sort|reverse)$/.test(n)) return { v: "ok", why: "[list.modifiers]: insert/splice/sort keep references" };
      if (n === "pop_front") return front ? { v: "inv", why: "erases the first" } : { v: "ok", why: "erases the first" };
      if (n === "pop_back") return front ? { v: "ok", why: "erases the last" } : { v: "inv", why: "erases the last" };
      if (n === "resize") return big ? { v: "ok", why: "grow inserts" } : front ? { v: "ok", why: "shrink erases at the end" } : { v: "inv", why: "shrink erases the last" };
      if (n === "remove") return front ? { v: "inv", why: "removes the first's value" } : { v: "ok", why: "removes the first's value" };
      if (n === "remove_if") return { v: "inv", why: "predicate true: removes all" };
      if (n === "unique") return front ? { v: "ok", why: "keeps the first of each group" } : { v: "inv", why: "removes all but the first" };
      if (n === "erase") return erasedFront && front ? { v: "inv", why: "erases the first" } : a.pos === "all" ? { v: "inv", why: "erases all" } : { v: "ok", why: "erases another" };
      if (n === "erase_after") return a.text.length === 2 ? { v: "inv", why: "erases all after the first" } : { v: "ok", why: "erases the second" };
      return { v: "?", why: "list member" };
    }
    case "map": case "unordered": {
      if (OBSERVERS.test(n) && n !== "max_load_factor") return { v: "ok", why: "observer" };
      const it = sp.cat === "unordered" && b.via === "iter";
      if (insertish || n === "merge") return it ? { v: "inv", why: "[unord.req]: rehash invalidates iterators" } : { v: "ok", why: "insert keeps references" };
      if (/^(rehash|reserve|max_load_factor)$/.test(n)) return it ? { v: "inv", why: "rehash invalidates iterators" } : { v: "ok", why: "rehash keeps references" };
      if ((n === "erase" || n === "extract") && sp.cat === "unordered" && b.via === "loop" && a.pos !== "all") return { v: "?", why: "unordered: the first element is unspecified" };
      if (n === "erase" || n === "extract") return a.pos === "all" || a.text[0] === "k0" || a.text[0] === "c.begin()" ? { v: "inv", why: "erases the borrowed element" } : { v: "?", why: "erase" };
      return { v: "?", why: "associative member" };
    }
    case "holder": {
      if (OBSERVERS.test(n) || /^(release)$/.test(n)) return { v: "ok", why: "observer or release" };
      if (/^(reset|emplace|operator=|swap)$/.test(n)) {
        if (n === "operator=" && (id === "optional" || id === "variant") && b.via !== "view" && /S\('n'\)|"hello"|other\b/.test(a.text.join()) && !/nullopt/.test(a.text.join())) return { v: "ok", why: "assigns the held value in place" };
        return { v: "inv", why: "destroys or replaces the held object" };
      }
      return { v: "?", why: "holder member" };
    }
  }
  return { v: "?", why: "no rule" };
}

// ---------------------------------------------------------------------------------------------
export const INCLUDES = ["any", "array", "deque", "forward_list", "functional", "list", "map", "memory", "optional", "set", "span", "string", "string_view", "unordered_map", "unordered_set", "utility", "variant", "vector"].map((h) => `#include <${h}>\n`).join("");
const PRELUDE = `inline std::string S(char ch) { return std::string(40, ch); }\n`;

// Borrows another rule refuses on their own (a no-call control shows it), left out: raw pointers from
// data() or &*o, iterators of node containers and deque, any_cast, forward_list (not on the library list).
const BANNED_BORROWS: Record<string, string[]> = {
  vector: ["ptr"], deque: ["iter"], list: ["iter"], array: ["ptr"], span: ["ptr"], string_view: ["ptr"],
  optional: ["ptr"], variant: ["ptr"], shared_ptr: ["ptr"],
};
const LEFT_OUT: Record<string, string> = { forward_list: "not on the Safe C++ library list", any: "any_cast takes a raw pointer" };

// Refusals of calls the standard says keep the borrow: the checker treats every non-const member
// outside its accessor list as freeing the whole container. Listed so a new over-strict member shows.
export const LIBMEMBERS_KNOWN: [RegExp, string][] = [
  // keepsSafeCXXElementReferences accepts these for a reference, span or string_view; what is left:
  [/^(list|map|set|unordered_map|unordered_set|deque)\/(push_\w+|emplace\w*|insert\w*|prepend_range|append_range|try_emplace|merge|sort|reverse|rehash|reserve|max_load_factor)\(.*\/loop$/, "insert keeps references, but a range-for loop's iterator is still refused"],
  [/^list\/(sort|merge)\(.*_Comp\)/, "sort or merge with a comparison, which is taken as changing the elements"],
  [/^(list|deque)\/resize\(/, "resize keeps references when it grows"],
  [/^(list|map|set|unordered_map|unordered_set)\/(insert|emplace\w*|try_emplace|insert_range|splice)\((const_iterator|node_type)/, "another rule: a node container iterator argument"],
  [/^(vector|deque|list)\/(pop_back|pop_front|resize|unique|erase|remove)\(/, "erases an element other than the borrowed one"],
  [/^vector\/reserve\(/, "reserve below capacity does nothing"],
  [/\/swap\(/, "swap keeps references (they follow the elements)"],
  [/^(optional|variant)\/operator=\(/, "assigns the held value in place"],
  [/^optional\/(operator\*|value)\(\)&&/, "an rvalue accessor moves nothing"],
  [/^unique_ptr\/(release|get_deleter)\(/, "release and get_deleter do not destroy the object"],
  [/^array\/fill\(/, "fill assigns, elements stay"],
  [/^(map|unordered_map)\/operator\[\]\(/, "operator[] of an existing key inserts nothing"],
  [/^function\/operator=\(/, "the borrow is the function object itself"],
  // Another rule refuses the call itself, whatever the borrow.
  [/const(char|value_type)\*|\/copy\(/, "another rule: a raw pointer argument"],
  [/\/(data|get)\(\)/, "another rule: a raw pointer result"],
  [/^shared_ptr\//, "another rule: a shared_ptr to a non-const object"],
  [/\/(and_then|transform|or_else)\(/, "another rule: a callable with writable reference parameters"],
  [/^string\/operator\[\]\(size_type\)\//, "another rule: writing a std::string through []"],
  [/^unique_ptr\/operator\*\(\)c\//, "another rule: a non-const object through a const unique_ptr"],
];

export type LibProg = { id: string; src: string; expect: "accept" | "refuse"; why: string; known?: string };
export function libMemberPrograms(snapshotPath: string): { progs: LibProg[]; undecided: number; skipped: Map<string, number>; members: number } {
  const api: Record<string, Row[]> = JSON.parse(readFileSync(snapshotPath, "utf8"));
  const progs: LibProg[] = [];
  const skipped = new Map<string, number>();
  const skip = (why: string) => skipped.set(why, (skipped.get(why) ?? 0) + 1);
  let undecided = 0, members = 0;
  const wrap = (body: string) => INCLUDES + PRELUDE + body + "#ifdef BODY\nint main() { return test() == 0; }\n#endif\n";
  for (const id of Object.keys(SPECS)) if (!api[id]) throw new Error(`libmembers: no snapshot rows for ${id}`);
  for (const [id, sp] of Object.entries(SPECS)) {
    if (LEFT_OUT[id]) { skip(`${id}: ${LEFT_OUT[id]}`); continue; }
    const borrows = Object.entries(sp.borrows).filter(([bid]) => !(BANNED_BORROWS[id] ?? []).includes(bid));
    for (const [bid, b] of borrows) {
      const close = b.via === "loop" ? "  }\n  return 0;\n" : "";
      progs.push({ id: `libmembers/${id}/(control)/${bid}`, src: wrap(`char test() {\n  ${sp.setup}\n  ${sp.args}\n  ${b.decl}\n  return ${b.use};\n${close}}\n`), expect: "accept", why: "no call" });
    }
    // Overloads that differ only in template parameters (variant::emplace<I> and emplace<T>) print
    // alike: number the later ones so each program has its own id and file.
    const tags = new Map<string, number>();
    for (const m of api[id].map(toMember)) {
      members++;
      const hasSize = m.params.some((p) => /^(size_type|difference_type|ptrdiff_t)$/.test(p.type));
      // A count of 100 grows an owning container past its capacity; 2 stays inside it.
      for (const big of hasSize && sp.owns && !m.isConst && !OBSERVERS.test(m.name) ? [false, true] : [false]) {
        const a = buildArgs(id, sp, m, big);
        if ("skip" in a) { skip(a.skip); break; }
        const call = `${m.refq === "&&" ? (m.isConst ? "std::move(std::as_const(c))" : "std::move(c)") : m.isConst ? "std::as_const(c)" : "c"}.${m.name}(${a.text.join(", ")})`;
        let tag = `${m.name}(${m.params.map((p) => p.type.replace(/\s+/g, ""))})${m.isConst ? "c" : ""}${m.refq}${big ? "/n100" : ""}`;
        const seen = tags.get(tag) ?? 0;
        tags.set(tag, seen + 1);
        if (seen) tag += `#${seen + 1}`;
        for (const [bid, b] of borrows) {
          const std = stdRule(id, sp, m, a, b, big);
          if (std.v === "?") { undecided++; continue; }
          const close = b.via === "loop" ? "  }\n  return 0;\n" : "";
          const pid = `${id}/${tag}/${bid}`;
          const known = std.v === "ok" ? LIBMEMBERS_KNOWN.find(([re]) => re.test(pid))?.[1] : undefined;
          progs.push({ id: `libmembers/${pid}`, src: wrap(`char test() {\n  ${sp.setup}\n  ${sp.args}\n  ${b.decl}\n  ${call};\n  return ${b.use};\n${close}}\n`), expect: std.v === "inv" ? "refuse" : "accept", why: std.why, known });
        }
      }
    }
  }
  return { progs, undecided, skipped, members };
}
