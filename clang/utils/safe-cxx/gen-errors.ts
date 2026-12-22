// Generates safe-c-docs/errors.md from clang/include/clang/Sema/SafeCXXErrors.def, the one table of Safe C++
// error codes, and from the spike programs that carry a "// example: SCXnnnn" line (a refused one in bad/, an
// accepted one in good/). The spike gate compiles those programs, and a bad/ example must name its code in its
// "// expect:" line, so each example in the doc is checked to give the error it sits under.
//   bun clang/utils/safe-cxx/gen-errors.ts          rewrite errors.md
//   bun clang/utils/safe-cxx/gen-errors.ts --check  exit 1 if it is stale or the table is malformed (docs gate)
import { readFileSync, writeFileSync, readdirSync, existsSync } from "fs";
import { join } from "path";

const root = join(import.meta.dir, "../../..");
const defPath = join(root, "clang/include/clang/Sema/SafeCXXErrors.def");
const outPath = join(root, "safe-c-docs/errors.md");
const spike = join(root, "clang/utils/safe-cxx/spike");
const check = process.argv.includes("--check");

const cstr = (lits: string) =>
  [...lits.matchAll(/"((?:[^"\\]|\\.)*)"/g)].map((m) => m[1]).join("")
    .replace(/\\n/g, "\n").replace(/\\"/g, '"').replace(/\\\\/g, "\\");

type Entry = { num: number; rule: string; code: string; name: string; error: string; notes: string[]; doc: string; unsafeSubject: boolean };
const def = readFileSync(defPath, "utf8");
const lit = String.raw`(?:"(?:[^"\\]|\\.)*"\s*)+`;
const re = new RegExp(String.raw`((?:^//[^\n]*\n)*)^SCX\(\s*(\d+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(${lit}),\s*(${lit})\)`, "gm");
const entries: Entry[] = [];
const problems: string[] = [];
for (const m of def.matchAll(re)) {
  const num = Number(m[2]);
  // "// doc:" lines above an entry go into the doc as more detail.
  const doc = [...m[1].matchAll(/^\/\/ doc: ?(.*)$/gm)].map((d) => d[1]).join(" ");
  // "// unsafe-subject" marks a rule about code that is already __unsafe: only its fixes may name __unsafe.
  const unsafeSubject = /^\/\/ unsafe-subject$/m.test(m[1]);
  entries.push({ num, rule: m[3], code: "SCX" + String(num).padStart(4, "0"), name: m[4], error: cstr(m[5]),
    notes: cstr(m[6]).split("\n").filter(Boolean), doc, unsafeSubject });
}
// Every SCX( line must have parsed: a typo would otherwise drop a code from the doc without a word.
const lines = (def.match(/^SCX\(/gm) ?? []).length;
if (lines !== entries.length) problems.push(`${lines} SCX( lines but ${entries.length} parsed`);
if (entries.length < 30) problems.push(`only ${entries.length} codes parsed`);
const seen = new Map<number, string>();
for (const e of entries) {
  if (seen.has(e.num)) problems.push(`${e.code} used by ${seen.get(e.num)} and ${e.name}`);
  seen.set(e.num, e.name);
  if (!/; /.test(e.error)) problems.push(`${e.code} error has no "; why" clause`);
  if (/—|\byet\b/.test(e.error + " " + e.notes.join(" ")))
    problems.push(`${e.code} has an em-dash or "yet"`);
  // A fix never says to opt out of the checks. A rule about __unsafe code may name __unsafe in its fixes.
  const notes = e.notes.join(" ");
  if (/-fsafe-cxx|-fno-|not Safe C\+\+/.test(notes) || (!e.unsafeSubject && /__unsafe/.test(notes)))
    problems.push(`${e.code} suggests __unsafe, a flag or a file outside Safe C++`);
}

// The safety rules, and the codes under each. A rule nothing enforces is a rule the page should not claim.
const rules = [...readFileSync(join(root, "clang/include/clang/Sema/SafetyRules.def"), "utf8").matchAll(
  new RegExp(String.raw`^SAFETY_RULE\((\d+),\s*(\w+),\s*(${lit}),\s*(${lit})\)`, "gm"))]
  .map((m) => ({ num: Number(m[1]), name: m[2], title: cstr(m[3]), text: cstr(m[4]) }));
if (rules.length < 11) problems.push(`only ${rules.length} safety rules parsed`);
for (const e of entries) if (!rules.some((r) => r.name === e.rule)) problems.push(`${e.code} names no safety rule: ${e.rule}`);
for (const r of rules) if (!entries.some((e) => e.rule === r.name)) problems.push(`no code enforces rule ${r.num}, ${r.title}`);

// Every code needs a bad/ program that is refused with it, or the rule could stop firing unnoticed. An expect line
// quotes part of the message, so look for a run of the message's fixed text (or the code itself) in those lines.
const expects = readdirSync(join(spike, "bad")).filter((f) => f.endsWith(".cpp"))
  .map((f) => readFileSync(join(spike, "bad", f), "utf8").match(/^\/\/ expect: (.*)$/m)?.[1] ?? "").join("\n");
const RUN = 20;
// A program cannot choose another standard library; clang/test/SemaCXX/safe-cxx-requires-libcxx.cpp does.
const testedElsewhere = new Set(["SCX0195"]);
for (const e of entries) {
  if (testedElsewhere.has(e.code)) continue;
  const pieces = e.error.split(/'?%(?:select\{[^}]*\})?\d'?/).filter((p) => p.trim().length > 5);
  const quoted = (p: string) => p.length <= RUN ? expects.includes(p)
    : Array.from({ length: p.length - RUN + 1 }, (_, i) => p.slice(i, i + RUN)).some((w) => expects.includes(w));
  if (!expects.includes(`[${e.code}]`) && !pieces.some(quoted))
    problems.push(`${e.code} ${e.name}: no program in spike/bad expects it`);
}

// Examples: "// example: SCXnnnn" in a spike program.
const examples = new Map<string, { bad?: string; good?: string }>();
for (const dir of ["bad", "good"] as const) {
  for (const f of readdirSync(join(spike, dir)).filter((f) => f.endsWith(".cpp")).sort()) {
    const src = readFileSync(join(spike, dir, f), "utf8");
    for (const m of src.matchAll(/^\/\/ example: (SCX\d{4})$/gm)) {
      const ex = examples.get(m[1]) ?? {};
      if (ex[dir]) continue;
      if (dir === "bad" && !(src.match(/^\/\/ expect: (.*)$/m)?.[1] ?? "").includes(`[${m[1]}]`))
        problems.push(`bad/${f}: its // expect: line must name [${m[1]}]`);
      ex[dir] = src.replace(/^\/\/ (expect|example|flags): .*\n/gm, "").trim();
      examples.set(m[1], ex);
    }
  }
}
for (const code of examples.keys())
  if (!entries.some((e) => e.code === code)) problems.push(`example for unknown code ${code}`);

// "?N " and "!N " pick a note by whether the call site has argument N: in the doc, a fix built from the code
// shows as its template, and the generic form follows it.
const show = (s: string) => {
  const t = s.replace(/^[?!]\d /, "").replace(/%(\d)/g, "…");
  return t === "…" ? "(a fix written for the code at hand, when the compiler can build one)" : t;
};
const out: string[] = [
  "# Safe C++ error codes",
  "",
  "<!-- Generated by clang/utils/safe-cxx/gen-errors.ts from clang/include/clang/Sema/SafeCXXErrors.def; do not edit. -->",
  "",
  "Each Safe C++ refusal prints one error, ending in its code, and one note per way to fix it, the most common first.",
  "`…` stands for a name from your code. The examples are spike programs the compiler gate runs.",
  "",
];
for (const e of [...entries].sort((a, b) => a.num - b.num)) {
  const [what, ...why] = show(e.error).split("; ");
  out.push(`## ${e.code}: ${what}`, "", "```", `error: ${show(e.error)} [${e.code}]`,
    ...e.notes.map((n) => `note: ${show(n)}`), "```", "");
  const rule = rules.find((r) => r.name === e.rule);
  if (rule) out.push(`**Rule ${rule.num}, ${rule.title}:** ${rule.text}`, "");
  out.push(`**Why:** ${why.join("; ")}.${e.doc ? " " + e.doc : ""}`, "");
  out.push("**Fixes:**", "", ...e.notes.map((n) => `- ${show(n).replace(/^or /, "")}`), "");
  const ex = examples.get(e.code);
  if (ex?.bad) out.push("Refused:", "", "```cpp", ex.bad, "```", "");
  if (ex?.good) out.push("Accepted:", "", "```cpp", ex.good, "```", "");
}
const text = out.join("\n").replace(/\n+$/, "\n");

if (problems.length) { for (const p of problems) console.log("FAIL " + p); process.exit(1); }
const ex = [...examples.values()];
const summary = `${entries.length} codes, ${ex.filter((x) => x.bad).length} refused and ${ex.filter((x) => x.good).length} accepted examples`;
if (check) {
  const old = existsSync(outPath) ? readFileSync(outPath, "utf8") : "";
  if (old !== text) { console.log("FAIL safe-c-docs/errors.md is stale: run bun clang/utils/safe-cxx/gen-errors.ts"); process.exit(1); }
  console.log(`errors.md: up to date, ${summary}`);
} else {
  writeFileSync(outPath, text);
  console.log(`wrote safe-c-docs/errors.md: ${summary}`);
}
