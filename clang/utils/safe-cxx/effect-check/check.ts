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
//
// Fails closed: a failing case, a reads/keeps-elements entry with no recipe
// that is not in SKIP below, a compile error, or fewer cases than MIN_CASES.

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

// Entries with no recipe, on purpose. Each says why.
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

function readNotes(): Entry[] {
  const y = Bun.YAML.parse(require("fs").readFileSync(NOTES, "utf8")) as any;
  const out: Entry[] = [];
  const walk = (ns: any) => {
    if (ns.Name !== "std") return;
    for (const t of ns.Tags ?? [])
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
const ITER = new Set(["begin", "end", "rbegin", "rend", "cbegin", "cend", "data", "front", "back"]);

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
  return e.effect === "reads" ? readsRecipes(k.family, e.method) : keepsRecipes(k.family, k.tag, e.method);
}

// ---- generation ----

interface CaseInfo { name: string; entry: string; kind: string; recipe: string; state: string; pos: string }

function genCase(k: Kind, rc: Recipe, state: string, pos: number): string {
  const src = rc.from === "o" ? "o" : "c";
  const base = rc.from === "o" ? "50000" : "0";
  const idx = rc.from === "o" ? "1" : `pick(n, ${pos})`;
  const loc = k.locate.replace("SRC", src).replace("BASE", base);
  return `{
  using C = ${k.decl(state)};
  ${k.build(state)}
  long i = ${idx};
  ${rc.from || rc.withO ? "C o; fill(o, 50000, 8);" : ""}
  auto &r = ${loc};
  const void *addr = &r;
  std::remove_cvref_t<decltype(r)> saved = r;
  ${rc.call};
  CHECK(r == saved, "value changed");
  CHECK(${k.relocate} == addr, "element moved or gone");
  (void)n;
}`;
}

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
                            body: genCase(k, rc, st, p) });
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

async function main() {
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

  const fails = results.filter((x) => !x.ok);
  console.log(`effect notes: ${covered.size} reads/keeps-elements entries covered, ${skipped.length} skipped, ${missing.length} without a recipe`);
  for (const [k, why] of skipped) console.log(`  skip ${k}: ${why}`);
  for (const k of missing) console.log(`  NO RECIPE ${k}`);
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
  const bad = fails.length || missing.length || compileFail || tooFew || results.length === 0;
  process.exit(bad ? 1 : 0);
}

await main();
