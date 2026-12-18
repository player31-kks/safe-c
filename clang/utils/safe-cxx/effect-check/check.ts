// check.ts: checks the SafeCXXEffect notes on std containers against what
// libc++ does. For every `reads` and `keeps-elements` entry in
// clang/lib/Headers/safecxx-std.apinotes it builds programs that take a
// reference to an element, call the member, then read the reference and look
// the element up again: the address and value must be unchanged. The programs
// run under ASan with libc++ debug hardening, against the macOS SDK's libc++
// headers and the system libc++.dylib, so a freed element is a hard error.
//
//   bun check.ts                      run every case; exit 1 on any failure
//   --only <substring of case name>   run a subset (skips the case-count floor)
//   --override tag::method=effect     pretend the notes say this (gate self-test)
//   --cxx <clang++>  --keep <dir> (keep the generated sources and binaries)
//   --coverage-only                   only the note coverage check below
//   --safecxx <clang++>               the fork compiler for it (or SAFECXX)
//
// A `reads` case also holds an iterator to the element across the call and
// checks it still names it. Before running, every `reads` member is looked up
// in the SDK's libc++ declarations: it must have a const overload, since a
// member with none is one libc++ itself treats as changing the object.
//
// Fails closed: a failing case, a reads/keeps-elements entry with no recipe
// that is not in SKIP below, a SKIP entry whose member a compile probe finds
// after all, a reads member with no const overload, a compile error, fewer
// cases than MIN_CASES, or fewer entries checked or skipped than the notes have.
//
// Then coverage: the fork compiler lists every std member the spike programs
// and ports call by name with no SafeCXXEffect or SafeCXXMember note, and every
// std class they use with no SafeCXXOwns note and no borrow rule
// (-fsafe-cxx-check-effect-notes). Any such member or class fails the gate, as
// does a file it did not finish.

import { mkdtempSync, mkdirSync, rmSync, writeFileSync } from "fs";
import { tmpdir, availableParallelism } from "os";
import { join, resolve } from "path";

const DIR = import.meta.dir;
const REPO = resolve(DIR, "../../../..");
const NOTES = join(REPO, "clang/lib/Headers/safecxx-std.apinotes");
// A floor well under today's count: a recipe table that silently stops
// generating cases must fail, not pass with nothing checked.
const MIN_CASES = 5000;

const args = process.argv.slice(2);
const opt = (name: string) => {
  const k = args.indexOf(name);
  return k >= 0 ? args[k + 1] : undefined;
};
const only = opt("--only");
const keep = opt("--keep");
const overrides = args.flatMap((a, k) => (args[k - 1] === "--override" ? [a] : []));
const CXX = opt("--cxx") ?? process.env.EFFECT_CXX ?? "/opt/homebrew/opt/llvm/bin/clang++";
const SDK = (process.env.SDKROOT ||
  Bun.spawnSync(["xcrun", "--show-sdk-path"]).stdout.toString().trim());
const JOBS = availableParallelism();

// Entries with no recipe, on purpose. Each says why. A reason that starts
// "libc++ <class> has no" is checked by a compile probe (`using C::member;`
// must fail), so a libc++ that adds the member turns this gate red.
const SKIP: Record<string, string> = {
  // Members libc++ does not declare; the note matches nothing.
  "deque::data": "libc++ deque has no data()",
  "set::try_emplace": "libc++ set has no try_emplace",
  "multiset::try_emplace": "libc++ multiset has no try_emplace",
  "multimap::try_emplace": "libc++ multimap has no try_emplace",
  "unordered_set::try_emplace": "libc++ unordered_set has no try_emplace",
  "unordered_multiset::try_emplace": "libc++ unordered_multiset has no try_emplace",
  "unordered_multimap::try_emplace": "libc++ unordered_multimap has no try_emplace",
  // A proxy, not a reference: there is no element address to hold.
  "bitset::operator[]": "returns bitset::reference, a proxy with no element address",
};

// ---- the notes ----

type Effect = "reads" | "keeps-elements" | "invalidates";
interface Entry { tag: string; method: string; effect: Effect; where?: string }

const NOT_CONTAINERS = new Set([
  "__bounded_iter", "__static_bounded_iter", "__wrap_iter", "__map_iterator", "__map_const_iterator",
  "__tree_iterator", "__tree_const_iterator", "__deque_iterator", "reverse_iterator", "initializer_list",
  "__set_node_handle_specifics",
]);

function readNotes(): Entry[] {
  const y = Bun.YAML.parse(require("fs").readFileSync(NOTES, "utf8")) as any;
  const out: Entry[] = [];
  const walk = (ns: any) => {
    if (ns.Name !== "std") return;
    for (const t of ns.Tags ?? [])
      // An iterator or a node handle holds no elements of its own: what
      // its operator* hands out is the element the container's begin, find or
      // extract entry already checks here.
      if (!NOT_CONTAINERS.has(t.Name))
      for (const m of t.Methods ?? [])
        if (m.SafeCXXEffect)
          out.push({ tag: t.Name, method: m.Name, effect: m.SafeCXXEffect,
                     where: m.Where ? JSON.stringify(m.Where.Parameters) : undefined });
    for (const sub of ns.Namespaces ?? []) walk(sub);
  };
  for (const ns of y.Namespaces ?? []) walk(ns);
  for (const o of overrides) {
    const m = /^(\w+)::(.+)=(reads|keeps-elements)$/.exec(o);
    if (!m) throw new Error(`bad --override ${o}`);
    const [, tag, method, effect] = m;
    const prev = out.filter((e) => e.tag === tag && e.method === method);
    if (!prev.length) throw new Error(`--override ${o}: no such entry in the notes`);
    console.log(`OVERRIDE: treating ${tag}::${method} as ${effect} (the notes say ${prev[0].effect})`);
    for (const e of prev) e.effect = effect as Effect;
  }
  return out;
}

// ---- containers ----

// family picks the recipes; build declares `C c` and `long n`.
interface Kind {
  tag: string;
  family: string;
  T: string;
  name: string;
  decl: (state: string) => string;
  states: string[];
  build: (state: string) => string;
  // How r is bound, and how the element is found again afterwards.
  locate: string; // uses SRC, BASE, i
  relocate: string; // uses saved, i
}

const N: Record<string, number> = { small: 1, large: 1000, mid: 16 };
const filled = (s: string) => {
  switch (s) {
    case "small": case "large": case "mid":
      return `C c; fill(c, 0, ${N[s]});`;
    // reserve, then fill to exactly capacity(): the next growth reallocates.
    case "full": return `C c; c.reserve(16); fill(c, 0, (long)c.capacity());`;
    case "fullbig": return `C c; c.reserve(1000); fill(c, 0, (long)c.capacity());`;
    case "block": return `C c; fill(c, 0, deque_block<typename C::value_type>());`;
    case "block2": return `C c; fill(c, 0, 2 * deque_block<typename C::value_type>());`;
    case "blockfront":
      return `C c; for (long j = 0; j < deque_block<typename C::value_type>(); ++j) c.push_front(el<C>(j));`;
    // The next insert of a new key goes past max_load_factor and rehashes.
    case "loadedge":
      return `C c; c.max_load_factor(1.0f); c.reserve(16);
  for (long j = 0; (float)(c.size() + 1) <= c.bucket_count() * c.max_load_factor(); ++j) c.insert(el<C>(j));
  CHECK((float)(c.size() + 1) > c.bucket_count() * c.max_load_factor(), "loadedge state");`;
  }
  throw new Error(`state ${s}`);
};
const withN = (s: string) => `${filled(s)} long n = (long)std::distance(c.begin(), c.end());`;

const byValue = { locate: "elem(SRC, BASE, i)", relocate: "find_val(c, saved)" };
const byIndex = { locate: "elem(SRC, BASE, i)", relocate: "&elem(c, 0, i)" };

function kinds(): Kind[] {
  const out: Kind[] = [];
  const add = (tag: string, family: string, T: string, d: string, states: string[],
               how: { locate: string; relocate: string }, build: (s: string) => string = withN) =>
    out.push({ tag, family, T, name: `${tag}<${T}>`, decl: () => d, states, build, ...how });
  for (const T of ["int", "std::string"]) {
    add("vector", "vector", T, `std::vector<${T}>`, ["small", "large", "full", "fullbig"], byValue);
    add("deque", "deque", T, `std::deque<${T}>`, ["small", "large", "block", "block2", "blockfront"], byValue);
    add("list", "list", T, `std::list<${T}>`, ["small", "large", "mid"], byValue);
    add("forward_list", "forward_list", T, `std::forward_list<${T}>`, ["small", "large", "mid"], byValue);
    for (const t of ["set", "multiset"]) add(t, "set", T, `std::${t}<${T}>`, ["small", "large"], byValue);
    for (const t of ["map", "multimap"]) add(t, "map", T, `std::${t}<${T}, ${T}>`, ["small", "large"], byValue);
    for (const t of ["unordered_set", "unordered_multiset"])
      add(t, "uset", T, `std::${t}<${T}>`, ["small", "large", "loadedge"], byValue);
    for (const t of ["unordered_map", "unordered_multimap"])
      add(t, "umap", T, `std::${t}<${T}, ${T}>`, ["small", "large", "loadedge"], byValue);
    for (const t of ["flat_set", "flat_multiset"]) add(t, "fset", T, `std::${t}<${T}>`, ["small", "large"], byValue);
    for (const t of ["flat_map", "flat_multimap"]) add(t, "fmap", T, `std::${t}<${T}, ${T}>`, ["small", "large"], byValue);
    out.push({ tag: "array", family: "array", T, name: `array<${T}>`, states: ["small", "large"],
      decl: (s) => `std::array<${T}, ${N[s]}>`,
      build: (s) => `C c{}; for (long j = 0; j < ${N[s]}; ++j) c[j] = mk<${T}>(j); long n = ${N[s]};`, ...byIndex });
    add("span", "span", T, `std::span<${T}>`, ["small", "large"], byIndex,
      (s) => `std::vector<${T}> backing; fill(backing, 0, ${N[s]}); C c(backing); long n = ${N[s]};`);
    add("valarray", "valarray", T, `std::valarray<${T}>`, ["small", "large"], byIndex,
      (s) => `C c(${N[s]}); for (long j = 0; j < ${N[s]}; ++j) c[j] = mk<${T}>(j); long n = ${N[s]};`);
    add("queue", "queue", T, `std::queue<${T}>`, ["small", "large"],
      { locate: "SRC.front()", relocate: "&c.front()" },
      (s) => `C c; for (long j = 0; j < ${N[s]}; ++j) c.push(mk<${T}>(j)); long n = ${N[s]};`);
    const one = { locate: "*SRC", relocate: "&*c" };
    add("optional", "optional", T, `std::optional<${T}>`, ["one"], one, () => `C c(mk<${T}>(1)); long n = 1;`);
    add("expected", "optional", T, `std::expected<${T}, int>`, ["one"], one, () => `C c(mk<${T}>(1)); long n = 1;`);
    for (const [t, make] of [["shared_ptr", "make_shared"], ["unique_ptr", "make_unique"]]) {
      add(t, "ptr", T, `std::${t}<${T}>`, ["one"], one, () => `C c = std::${make}<${T}>(mk<${T}>(1)); long n = 1;`);
      out.push({ tag: t, family: "ptrarr", T, name: `${t}<${T}[]>`, states: ["small", "large"],
        decl: () => `std::${t}<${T}[]>`, ...byIndex,
        build: (s) => `C c(new ${T}[${N[s]}]); for (long j = 0; j < ${N[s]}; ++j) c[j] = mk<${T}>(j); long n = ${N[s]};` });
    }
  }
  add("basic_string", "string", "char", "std::string", ["small", "large", "full", "fullbig"], byIndex);
  add("basic_string_view", "sview", "char", "std::string_view", ["small", "large"], byIndex,
    (s) => `std::string backing; fill(backing, 0, ${N[s]}); C c(backing); long n = ${N[s]};`);
  return out;
}

// ---- recipes ----

// One call of the member. from "o": r is taken from a second container o
// (filled with 8 elements numbered 50000..) that the call moves elements out
// of; it is looked for in c afterwards. withO: o exists but r is from c.
interface Recipe { label: string; call: string; from?: "o"; withO?: boolean }
const r = (call: string, label = call): Recipe => ({ label, call });
const both = (call: string): Recipe[] => [
  { label: `${call} [r in c]`, call, withO: true },
  { label: `${call} [r in o]`, call, from: "o" },
];
const bulk = (m: string) => r(`for (long j = 0; j < 3000; ++j) c.${m}(NEW(j))`, `${m} x3000`);

const KEYED = new Set(["set", "map", "uset", "umap", "fset", "fmap"]);
const MAPS = new Set(["map", "umap", "fmap"]);
const ITER = new Set(["begin", "end", "rbegin", "rend", "cbegin", "cend", "crbegin", "crend", "data", "front", "back"]);

function readsRecipes(family: string, m: string): Recipe[] | null {
  const twice = (e: (c: string) => string) => [r(`sink(${e("c")})`), r(`sink(${e("std::as_const(c)")})`)];
  const single = family === "ptr" || family === "optional";
  if (ITER.has(m)) return single || family === "ptrarr" ? null : twice((c) => `${c}.${m}()`);
  if (m === "at") return twice((c) => (MAPS.has(family) ? `${c}.at(KEY(i))` : `${c}.at(i)`));
  if (m === "operator[]") return single || MAPS.has(family) ? null : twice((c) => `${c}[i]`);
  if (["find", "lower_bound", "upper_bound", "equal_range"].includes(m)) {
    if (KEYED.has(family)) return twice((c) => `${c}.${m}(KEY(i))`);
    if (family === "string" || family === "sview")
      return [...twice((c) => `${c}.find(c[i])`), r(`sink(c.find("zz"))`)];
    return null;
  }
  if (m === "operator*") return single ? twice((c) => `*${c}`) : null;
  if (m === "operator->") return single ? twice((c) => `${c}.operator->()`) : null;
  if (m === "value") return family === "optional" ? twice((c) => `${c}.value()`) : null;
  return null;
}

function keepsRecipes(family: string, tag: string, m: string): Recipe[] | null {
  const seqFront = ["deque", "list", "forward_list"].includes(family);
  // vector is here only for the gate self-test (--override vector::push_back=keeps-elements):
  // the notes mark its growth members invalidates, so no case uses these today.
  const seqBack = ["deque", "list", "vector"].includes(family);
  if ((m === "push_back" || m === "emplace_back") && seqBack) return [r(`c.${m}(NEW(0))`), bulk(m)];
  if ((m === "push_front" || m === "emplace_front") && seqFront) return [r(`c.${m}(NEW(0))`), bulk(m)];
  if (m === "append_range" && seqBack) return [r(`c.append_range(RNG(5))`), r(`c.append_range(RNG(3000))`)];
  if (m === "prepend_range" && seqFront) return [r(`c.prepend_range(RNG(5))`), r(`c.prepend_range(RNG(3000))`)];
  if (family === "list") {
    switch (m) {
      case "insert": return [r(`c.insert(c.begin(), NEW(0))`), r(`c.insert(c.end(), 3, NEW(0))`),
        r(`{ auto R = RNG(5); c.insert(c.begin(), R.begin(), R.end()); }`), r(`c.insert(c.end(), {NEW(0), NEW(1)})`)];
      case "emplace": return [r(`c.emplace(c.begin(), NEW(0))`)];
      case "insert_range": return [r(`c.insert_range(c.begin(), RNG(5))`)];
      case "splice": return [...both(`c.splice(c.end(), o)`), ...both(`c.splice(c.begin(), std::move(o))`),
        { label: "c.splice(c.begin(), o, std::next(o.begin())) [r in o]", call: `c.splice(c.begin(), o, std::next(o.begin()))`, from: "o" },
        ...both(`c.splice(c.begin(), o, o.begin(), o.end())`)];
      case "reverse": return [r(`c.reverse()`)];
      case "sort": return [r(`c.sort()`)];
      case "merge": return [...both(`c.merge(o)`), ...both(`c.merge(std::move(o))`)];
    }
  }
  if (family === "forward_list") {
    switch (m) {
      case "insert_after": return [r(`c.insert_after(c.before_begin(), NEW(0))`), r(`c.insert_after(c.begin(), 3, NEW(0))`),
        r(`{ auto R = RNG(5); c.insert_after(c.before_begin(), R.begin(), R.end()); }`),
        r(`c.insert_after(c.begin(), {NEW(0), NEW(1)})`)];
      case "emplace_after": return [r(`c.emplace_after(c.before_begin(), NEW(0))`)];
      case "insert_range_after": return [r(`c.insert_range_after(c.before_begin(), RNG(5))`)];
      case "splice_after": return [...both(`c.splice_after(c.before_begin(), o)`),
        ...both(`c.splice_after(c.before_begin(), std::move(o))`),
        // Moves the element after o.begin(), which is o's element 1, the one r names.
        { label: "c.splice_after(c.before_begin(), o, o.begin()) [r in o]", call: `c.splice_after(c.before_begin(), o, o.begin())`, from: "o" },
        ...both(`c.splice_after(c.before_begin(), o, o.before_begin(), o.end())`)];
      case "reverse": return [r(`c.reverse()`)];
      case "sort": return [r(`c.sort()`)];
      case "merge": return [...both(`c.merge(o)`), ...both(`c.merge(std::move(o))`)];
    }
  }
  if (["set", "map", "uset", "umap"].includes(family)) {
    const unique = !tag.includes("multi");
    switch (m) {
      case "insert": {
        const out = [r(`c.insert(NEW(0))`), r(`c.insert(c.begin(), NEW(0))`), r(`c.insert(c.end(), NEW(0))`),
          r(`{ auto R = RNG(50); c.insert(R.begin(), R.end()); }`), r(`c.insert({NEW(0), NEW(1)})`), bulk("insert"),
          // A node handle carries the element itself, so r into o must follow it into c.
          { label: "c.insert(o.extract(key of r)) [r in o]", call: `c.insert(o.extract(KEY(50001)))`, from: "o" as const },
          { label: "c.insert(c.end(), o.extract(key of r)) [r in o]", call: `c.insert(c.end(), o.extract(KEY(50001)))`, from: "o" as const }];
        // Inserting an existing key is a no-op; skipped for multi containers,
        // where it adds an equal element that find_val could find first.
        if (unique) out.push(r(`c.insert(el<C>(i))`, "c.insert(existing element)"));
        return out;
      }
      case "emplace": return [r(`c.emplace(NEW(0))`)];
      case "emplace_hint": return [r(`c.emplace_hint(c.end(), NEW(0))`), r(`c.emplace_hint(c.begin(), NEW(0))`)];
      case "try_emplace":
        if (!MAPS.has(family) || !unique) return null;
        return [r(`c.try_emplace(NEWK(0), NEWV(0))`), r(`c.try_emplace(c.end(), NEWK(0), NEWV(0))`),
          r(`c.try_emplace(KEY(i), NEWV(0))`, "c.try_emplace(existing key)")];
      case "insert_range": return [r(`c.insert_range(RNG(50))`), r(`c.insert_range(RNG(3000))`)];
      case "merge": return [...both(`c.merge(o)`), ...both(`c.merge(std::move(o))`)];
    }
    if (family === "uset" || family === "umap") {
      switch (m) {
        case "rehash": return [r(`c.rehash(4096)`), r(`c.rehash(0)`)];
        case "reserve": return [r(`c.reserve(5000)`), r(`c.reserve(0)`)];
        case "max_load_factor": return [r(`c.max_load_factor(0.25f)`), r(`c.max_load_factor(8.0f)`), r(`sink(c.max_load_factor())`)];
      }
    }
  }
  return null;
}

function recipes(k: Kind, e: Entry): Recipe[] | null {
  // A recipe says how to call the member; the effect says what must survive
  // the call. Either table serves either effect, so a mutating member wrongly
  // marked `reads` still gets called (and its reference and iterator checked).
  return readsRecipes(k.family, e.method) ?? keepsRecipes(k.family, k.tag, e.method);
}

// Kinds whose element an iterator can name (see iter_of in harness.h).
const ITERABLE = new Set(["vector", "deque", "list", "forward_list", "set", "map", "uset", "umap",
                          "fset", "fmap", "array", "span", "valarray", "string", "sview"]);

// ---- generation ----

interface CaseInfo { name: string; entry: string; kind: string; recipe: string; state: string; pos: string }

function genCase(k: Kind, rc: Recipe, state: string, pos: number, effect: Effect): string {
  const src = rc.from === "o" ? "o" : "c";
  const base = rc.from === "o" ? "50000" : "0";
  const idx = rc.from === "o" ? "1" : `pick(n, ${pos})`;
  const loc = k.locate.replace("SRC", src).replace("BASE", base);
  // keeps-elements promises nothing about iterators, so only reads checks one.
  const it = effect === "reads" && ITERABLE.has(k.family);
  return `{
  using C = ${k.decl(state)};
  ${k.build(state)}
  long i = ${idx};
  ${rc.from || rc.withO ? "C o; fill(o, 50000, 8);" : ""}
  auto &r = ${loc};
  const void *addr = &r;
  std::remove_cvref_t<decltype(r)> saved = r;
  ${it ? `auto it = iter_of(${src}, ${base}, i);\n  CHECK((const void *)&val(*it) == addr, "iterator setup");` : ""}
  ${rc.call};
  CHECK(r == saved, "value changed");
  CHECK(${k.relocate} == addr, "element moved or gone");
  ${it ? `CHECK((const void *)&val(*it) == addr && val(*it) == saved, "iterator no longer names the element");
  // Walk it to the end too: a libc++ deque iterator derefs through its element
  // pointer alone, and only stepping across a block reads its (maybe freed)
  // block-map pointer.
  for (auto j = it; j != std::end(${src}); ++j) sink(*j);` : ""}
  (void)n;
}`;
}

// ---- static: reads members against the SDK's libc++ declarations ----

// The headers that declare each class. A reads member must have at least one
// declaration `name(...) const` there.
const DECL_FILES: Record<string, string[]> = {
  vector: ["__vector/vector.h"], basic_string: ["string"], deque: ["deque"], list: ["list"],
  forward_list: ["forward_list"], set: ["set"], multiset: ["set"], map: ["map"], multimap: ["map"],
  unordered_set: ["unordered_set"], unordered_multiset: ["unordered_set"],
  unordered_map: ["unordered_map"], unordered_multimap: ["unordered_map"],
  flat_set: ["__flat_set/flat_set.h"], flat_multiset: ["__flat_set/flat_multiset.h"],
  flat_map: ["__flat_map/flat_map.h"], flat_multimap: ["__flat_map/flat_multimap.h"],
  unique_ptr: ["__memory/unique_ptr.h"], shared_ptr: ["__memory/shared_ptr.h"], array: ["array"],
  optional: ["optional"], expected: ["__expected/expected.h"], span: ["span"],
  basic_string_view: ["string_view"], queue: ["queue"], valarray: ["valarray"], bitset: ["bitset"],
};

function hasConstOverload(tag: string, method: string): string | null {
  const files = DECL_FILES[tag];
  if (!files) return `no header listed for ${tag} in DECL_FILES`;
  const fs = require("fs");
  const text = files.map((f) => fs.readFileSync(join(SDK, "usr/include/c++/v1", f), "utf8")).join("\n");
  const name = method.replace(/[[\]*>()-]/g, (ch) => "\\" + ch);
  // `name(` not preceded by an identifier character or `.`/`->` (a call).
  const re = new RegExp(`(?<![\\w.>])${name}\\s*\\(`, "g");
  let decls = 0;
  for (const m of text.matchAll(re)) {
    let k = m.index! + m[0].length, depth = 1;
    while (k < text.length && depth) { if (text[k] === "(") depth++; else if (text[k] === ")") depth--; k++; }
    decls++;
    if (/^\s*const\b/.test(text.slice(k, k + 40))) return null;
  }
  return decls ? `${decls} declarations of ${method}, none const` : `${method} not found in ${files.join(", ")}`;
}

// A SKIP entry that says the member is absent: compile `using C::member;`,
// which must fail, next to a control with a member C has, which must pass.
const ABSENT_PROBE: Record<string, string> = {
  deque: "std::deque<int>", set: "std::set<int>", multiset: "std::multiset<int>",
  multimap: "std::multimap<int, int>", unordered_set: "std::unordered_set<int>",
  unordered_multiset: "std::unordered_multiset<int>", unordered_multimap: "std::unordered_multimap<int, int>",
};

const POS = ["first", "mid", "last"];

function plan(entries: Entry[]) {
  const ks = kinds();
  const tus = new Map<string, { kind: Kind; cases: { info: CaseInfo; body: string }[] }>();
  const covered = new Set<string>(), skipped: [string, string][] = [], missing: string[] = [];
  const seen = new Set<string>();
  for (const e of entries) {
    if (e.effect === "invalidates") continue;
    const key = `${e.tag}::${e.method}`;
    // sort and merge carry one note per overload; the recipes cover the overloads the notes name.
    if (seen.has(key + e.effect)) continue;
    seen.add(key + e.effect);
    if (SKIP[key]) { skipped.push([key, SKIP[key]]); continue; }
    let any = false;
    for (const k of ks.filter((k) => k.tag === e.tag)) {
      const rs = recipes(k, e);
      if (!rs) continue;
      any = true;
      if (!tus.has(k.name)) tus.set(k.name, { kind: k, cases: [] });
      const tu = tus.get(k.name)!;
      for (const rc of rs)
        for (const st of k.states) {
          const poss = e.effect === "reads" || rc.from === "o" || k.states[0] === "one" ? [1] : [0, 1, 2];
          for (const p of poss) {
            const name = `${k.name} ${e.method} {${rc.label}} state=${st} pos=${rc.from === "o" ? "o[1]" : POS[p]}`;
            if (only && !name.includes(only)) continue;
            tu.cases.push({ info: { name, entry: `${key} (${e.effect})`, kind: k.name, recipe: rc.label, state: st, pos: POS[p] },
                            body: genCase(k, rc, st, p, e.effect) });
          }
        }
    }
    if (any) covered.add(key); else missing.push(`${key} (${e.effect})`);
  }
  return { tus: [...tus.values()].filter((t) => t.cases.length), covered, skipped, missing };
}

// ---- run ----

async function pool<T, R>(items: T[], n: number, f: (t: T) => Promise<R>): Promise<R[]> {
  const out: R[] = new Array(items.length);
  let next = 0;
  await Promise.all(Array.from({ length: Math.min(n, items.length) }, async () => {
    while (next < items.length) { const k = next++; out[k] = await f(items[k]); }
  }));
  return out;
}

async function run(cmd: string[], env?: Record<string, string>) {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe", env: { ...process.env, ...env } });
  const [out, err] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]);
  return { code: await p.exited, out, err };
}

// The lines of an ASan report or libc++ assertion that say what happened.
function summarize(err: string): string {
  const lines = err.split("\n");
  const pick = lines.filter((l) => /ERROR: AddressSanitizer|^SUMMARY|CHECK FAILED|libc\+\+ Hardening|assertion|is located/.test(l));
  return (pick.length ? pick : lines.filter((l) => l.trim()).slice(-3)).map((l) => l.trim()).join("\n      ");
}

// ---- coverage: every std member the Safe C++ programs call has a note ----

// Safe C++ reads a std member's effect from its note alone and takes a member
// with none at its worst, so a missing note shows up only as a refused
// program. This names it instead: the fork's compiler, with
// -fsafe-cxx-check-effect-notes, lists each std member a file calls that has
// no note, over the same programs and ports the cxx gate builds.
const SAFECXX = opt("--safecxx") ?? process.env.SAFECXX ?? join(REPO, "build.noindex/bin/clang++");
const SPIKE = join(REPO, "clang/utils/safe-cxx/spike");
// A floor under today's count (about 2,650 files): a glob that stops matching
// must fail, not pass with nothing checked.
const MIN_COVERAGE_FILES = 2500;

// The streams count as owning only because checked code cannot point them at
// a buffer or stream it chose: a stream noted SafeCXXOwns: true while one of
// these members lacks a banned note would let a stream outlive its buffer.
const STREAM_BANS: Record<string, string[]> = {
  ios_base: ["register_callback"],
  basic_ios: ["rdbuf", "tie", "set_rdbuf", "init", "move", "swap"],
  basic_istream: ["swap"],
  basic_ostream: ["swap"],
  basic_iostream: ["swap"],
};

function streamBanProblems(): string[] {
  const y = Bun.YAML.parse(require("fs").readFileSync(NOTES, "utf8")) as any;
  const std = (y.Namespaces ?? []).find((n: any) => n.Name === "std");
  const out: string[] = [];
  for (const [cls, need] of Object.entries(STREAM_BANS)) {
    const t = (std?.Tags ?? []).find((t: any) => t.Name === cls);
    if (t?.SafeCXXOwns !== true) continue;
    for (const m of need)
      if (!(t.Methods ?? []).some((x: any) => x.Name === m && x.SafeCXXMember === "banned"))
        out.push(`std::${cls} is noted owning but '${m}' has no banned note`);
  }
  return out;
}

async function coverage(): Promise<boolean> {
  const streams = streamBanProblems();
  for (const p of streams) console.log(`  STREAM BAN MISSING ${p}`);
  const { readdirSync, existsSync } = require("fs");
  const files: { src: string; cwd?: string }[] = [];
  for (const d of ["good", "bad", "trap"])
    for (const f of readdirSync(join(SPIKE, d)).sort())
      if (f.endsWith(".cpp")) files.push({ src: join(SPIKE, d, f) });
  const ports = join(REPO, "clang/utils/safe-cxx/ports");
  for (const p of readdirSync(ports).sort()) {
    const dir = join(ports, p);
    const cpp = existsSync(join(dir, "main.cpp")) ? ["main.cpp"]
      : (readdirSync(dir) as string[]).filter((f) => f.endsWith(".cpp")).sort().slice(0, 1);
    if (cpp.length) files.push({ src: join(dir, cpp[0]), cwd: dir });
  }
  const flags = ["-std=c++23", "-fsafe-cxx", "-w", "-fsyntax-only", "-ferror-limit=0", "-isystem", join(SPIKE, "include"),
    "-isystem", join(REPO, "safe-cxx-std"), "-isysroot", SDK, "-isystem", `${SDK}/usr/include/c++/v1`,
    "-Xclang", "-fsafe-cxx-check-effect-notes"];
  const missing = new Map<string, string[]>();
  const undecided = new Map<string, string[]>();
  const silent: string[] = [];
  let calls = 0;
  await pool(files, JOBS, async ({ src, cwd }) => {
    const p = Bun.spawn([SAFECXX, ...flags, src], { cwd, stdout: "pipe", stderr: "pipe" });
    const err = await new Response(p.stderr).text();
    await p.exited;
    const done = /checked the effect notes of (\d+) standard library members/.exec(err);
    // A file the compiler stopped on before the end (a crash, a fatal error)
    // checked nothing.
    if (!done) { silent.push(src.slice(REPO.length + 1)); return; }
    calls += +done[1];
    for (const m of err.matchAll(/no effect note for 'std::([^']+)'/g))
      missing.set(m[1], [...(missing.get(m[1]) ?? []), src.slice(REPO.length + 1)]);
    for (const m of err.matchAll(/no owns note for 'std::([^']+)'/g))
      undecided.set(m[1], [...(undecided.get(m[1]) ?? []), src.slice(REPO.length + 1)]);
  });
  console.log(`\nnote coverage: ${files.length} files, ${calls} std member calls, ${missing.size} members with no note, ${undecided.size} classes with no owns note`);
  for (const [k, fs] of [...missing].sort())
    console.log(`  NO NOTE std::${k} (${fs.length} files, e.g. ${fs[0]})`);
  for (const [k, fs] of [...undecided].sort())
    console.log(`  NO OWNS NOTE std::${k} (${fs.length} files, e.g. ${fs[0]})`);
  for (const f of silent.slice(0, 10)) console.log(`  NOT CHECKED ${f}`);
  const few = files.length < MIN_COVERAGE_FILES;
  if (few) console.log(`  only ${files.length} files, expected at least ${MIN_COVERAGE_FILES}`);
  return !(missing.size || undecided.size || silent.length || few || calls === 0 || streams.length);
}

async function main() {
  if (args.includes("--coverage-only")) process.exit((await coverage()) ? 0 : 1);
  const t0 = performance.now();
  const entries = readNotes();
  const { tus, covered, skipped, missing } = plan(entries);
  const work = keep ? (mkdirSync(keep, { recursive: true }), keep) : mkdtempSync(join(tmpdir(), "effect-check-"));
  const flags = ["-std=c++23", "-fsanitize=address", "-O1", "-g0",
    "-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG",
    // The SDK's libc++ headers and dylib, not the ones Homebrew's clang ships.
    "-nostdinc++", "-isystem", `${SDK}/usr/include/c++/v1`, "-isysroot", SDK, `-L${SDK}/usr/lib`,
    "-I", DIR, "-w"];
  let compileFail = 0;
  const results: { info: CaseInfo; ok: boolean; why?: string }[] = [];
  await pool(tus, JOBS, async (tu) => {
    // Names alone collide: shared_ptr<int> and shared_ptr<int[]> both flatten to shared_ptr_int_.
    const id = `${tus.indexOf(tu)}_${tu.kind.name.replace(/[^A-Za-z0-9]+/g, "_")}`;
    const src = join(work, `${id}.cpp`), bin = join(work, id);
    const fns = tu.cases.map((c, k) => `static void case_${k}() ${c.body}`).join("\n");
    const table = tu.cases.map((c, k) => `  {${JSON.stringify(c.info.name)}, case_${k}},`).join("\n");
    writeFileSync(src, `#include "harness.h"\n${fns}\nstatic const Case cases[] = {\n${table}\n};\nEFFECT_MAIN(cases)\n`);
    const cc = await run([CXX, ...flags, src, "-o", bin]);
    if (cc.code !== 0) {
      compileFail++;
      console.log(`COMPILE FAIL ${tu.kind.name}\n${cc.err.split("\n").filter((l) => /error/.test(l)).slice(0, 8).join("\n")}`);
      return;
    }
    // Run from case `from` on; a crash names the case after the last "ok".
    let from = 0;
    while (from < tu.cases.length) {
      const res = await run([bin, String(from)], { ASAN_OPTIONS: "detect_leaks=0:abort_on_error=0:print_summary=1" });
      const oks = [...res.out.matchAll(/^ok (\d+)$/gm)].map((m) => +m[1]);
      for (const k of oks) results.push({ info: tu.cases[k].info, ok: true });
      if (res.code === 0) break;
      const bad = oks.length ? oks[oks.length - 1] + 1 : from;
      if (bad >= tu.cases.length) { compileFail++; console.log(`${tu.kind.name}: exit ${res.code} after the last case\n${res.err}`); break; }
      results.push({ info: tu.cases[bad].info, ok: false, why: summarize(res.err) });
      from = bad + 1;
    }
  });

  // Static: every reads member has a const overload in libc++.
  const noConst: string[] = [];
  for (const k of new Set(entries.filter((e) => e.effect === "reads").map((e) => `${e.tag}::${e.method}`))) {
    const [tag, method] = k.split("::");
    if (/ has no /.test(SKIP[k] ?? "")) continue;  // the absence probe below covers it
    const why = hasConstOverload(tag, method);
    if (why) noConst.push(`${k}: ${why}`);
  }
  // A skip that claims libc++ lacks the member must still be true.
  const skipWrong: string[] = [];
  await pool(skipped.filter(([, why]) => / has no /.test(why)), JOBS, async ([k]) => {
    const [tag, method] = k.split("::");
    const C = ABSENT_PROBE[tag];
    if (!C) { skipWrong.push(`${k}: no ABSENT_PROBE type for ${tag}`); return; }
    const probe = async (m: string) => {
      const f = join(work, `absent_${tag}_${m}.cpp`);
      writeFileSync(f, `#include "harness.h"\nstruct P : ${C} { using ${C}::${m}; };\n`);
      return (await run([CXX, ...flags, "-fsyntax-only", f])).code === 0;
    };
    if (!(await probe("size"))) skipWrong.push(`${k}: the control probe (using ${C}::size) did not compile`);
    else if (await probe(method)) skipWrong.push(`${k}: skipped as absent, but ${C} declares ${method}`);
  });

  const fails = results.filter((x) => !x.ok);
  // One row per entry: how many cases ran and how many failed.
  const rows = new Map<string, { n: number; bad: number }>();
  for (const x of results) {
    const row = rows.get(x.info.entry) ?? { n: 0, bad: 0 };
    row.n++; if (!x.ok) row.bad++;
    rows.set(x.info.entry, row);
  }
  console.log(`${"entry".padEnd(52)} ${"cases".padStart(6)}  result`);
  for (const [entry, row] of [...rows].sort())
    console.log(`${entry.padEnd(52)} ${String(row.n).padStart(6)}  ${row.bad ? `FAIL (${row.bad})` : "pass"}`);
  const total = new Set(entries.filter((e) => e.effect !== "invalidates").map((e) => `${e.tag}::${e.method}${e.effect}`)).size;
  const accounted = rows.size + skipped.length;
  console.log(`\neffect notes: ${total} reads/keeps-elements entries, ${rows.size} checked by cases, ` +
    `${skipped.length} skipped, ${missing.length} without a recipe`);
  for (const [k, why] of skipped) console.log(`  skip ${k}: ${why}`);
  for (const k of missing) console.log(`  NO RECIPE ${k}`);
  for (const k of skipWrong) console.log(`  BAD SKIP ${k}`);
  for (const k of noConst) console.log(`  NO CONST OVERLOAD ${k}`);
  const short = !only && accounted < total;
  if (short) console.log(`  only ${accounted} of ${total} entries checked or skipped`);
  if (fails.length) {
    const byEntry = new Map<string, typeof fails>();
    for (const f of fails) byEntry.set(f.info.entry, [...(byEntry.get(f.info.entry) ?? []), f]);
    console.log(`\nWRONG against libc++ (${byEntry.size} entries):`);
    for (const [entry, fs] of byEntry) {
      console.log(`  ${entry}: ${fs.length} failing case(s), e.g.`);
      for (const f of fs.slice(0, 3)) console.log(`    ${f.info.name}\n      ${f.why}`);
    }
  }
  const secs = ((performance.now() - t0) / 1000).toFixed(1);
  const tooFew = !only && results.length < MIN_CASES;
  console.log(`\n${results.length} cases, ${results.length - fails.length} pass, ${fails.length} fail` +
    `${compileFail ? `, ${compileFail} TU(s) failed to compile` : ""}${tooFew ? `, below the floor of ${MIN_CASES}` : ""}` +
    `, ${secs}s`);
  if (!keep) rmSync(work, { recursive: true, force: true });
  const noted = only ? true : await coverage();
  const bad = !noted || fails.length || missing.length || compileFail || tooFew || results.length === 0 ||
    skipWrong.length || noConst.length || short;
  process.exit(bad ? 1 : 0);
}

await main();
