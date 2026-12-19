// Kind-closure gate for Safe C++: every concrete Stmt/Expr kind in StmtNodes.td has exactly one row in
// SafeCXXKinds.def, every row names a kind that exists, every Refused kind C++ code can reach has a census
// test that shows it refused, and every function a row cites as the one that follows or refuses the kind
// still exists. See README.md.
//
//   bun clang/utils/safe-cxx/kinds/check.ts
//
// The build enforces the first part too (the switch in kindStatus has no default and -Wswitch is an error);
// this runs in well under a second without a build and also covers the tests and citations.
import { readFileSync, readdirSync } from "node:fs";
import { join, resolve } from "node:path";

const R = resolve(import.meta.dir, "../../../..");
const read = (p: string) => readFileSync(join(R, p), "utf8");
const TD = "clang/include/clang/Basic/StmtNodes.td";
const DEF = process.env.KINDS_DEF ?? "clang/include/clang/Sema/SafeCXXKinds.def";

// Refused kinds no census test can show refused, and why. A row here that is no longer Refused, or that
// gains a census test, is stale and fails the gate.
const UNREACHABLE: Record<string, string> = {
  RecoveryExpr: "made only after an error, so the program is already refused",
  NoInitExpr: "made only inside a DesignatedInitUpdateExpr, which is refused (census-refused-builtins)",
  CXXExpansionStmtInstantiation: "made only from a CXXExpansionStmtPattern, which is refused",
  CXXExpansionSelectExpr: "made only inside an expansion statement, which is refused",
  MatrixSingleSubscriptExpr: "HLSL only: C++ refuses m[i] on a matrix before Safe C++ runs",
  MatrixElementExpr: "HLSL only: C++ has no matrix element accessor",
};
// Refused kinds whose Why says they occur only in templates that were never instantiated: the checker
// walks instantiations, and a template nobody instantiates emits no code.
const TEMPLATE_ONLY = /^only in uninstantiated templates/;

const errors: string[] = [];

const kinds = [...read(TD).matchAll(/^def (\w+)\s*:\s*StmtNode<([^>]*)>/gm)]
  .filter((m) => !/,\s*1\s*$/.test(m[2].replace(/\/\*.*?\*\//g, "")))
  .map((m) => m[1]);

type Row = { kind: string; status: string; body: string };
const rows: Row[] = [...read(DEF).matchAll(/^SAFE_CXX_KIND\((\w+),\s*(\w+),([\s\S]*?)\)\s*$/gm)].map((m) => ({
  kind: m[1],
  status: m[2],
  body: m[3],
}));

if (kinds.length < 200) errors.push(`only ${kinds.length} kinds read from ${TD}: the parser no longer matches`);
if (rows.length === 0) errors.push(`no rows read from ${DEF}`);

const seen = new Map<string, number>();
for (const r of rows) seen.set(r.kind, (seen.get(r.kind) ?? 0) + 1);
const kindSet = new Set(kinds);
for (const k of kinds) if (!seen.has(k)) errors.push(`${k}: in StmtNodes.td, no row in SafeCXXKinds.def`);
for (const [k, n] of seen) {
  if (!kindSet.has(k)) errors.push(`${k}: row in SafeCXXKinds.def, but no such concrete kind in StmtNodes.td`);
  if (n > 1) errors.push(`${k}: ${n} rows in SafeCXXKinds.def`);
}

// Refused kinds: a census test must show the census's own message for the kind.
const testDir = "clang/test/SemaCXX";
const census = readdirSync(join(R, testDir))
  .filter((f) => /^safe-cxx-census.*\.cpp$/.test(f))
  .map((f) => read(join(testDir, f)))
  .join("\n");
let refusedShown = 0;
for (const r of rows.filter((r) => r.status === "Refused")) {
  const shown = census.includes(`('${r.kind}')`);
  const why = r.body.match(/"((?:[^"\\]|\\.)*)"\s*$/)?.[1] ?? "";
  const exempt = UNREACHABLE[r.kind] ?? (TEMPLATE_ONLY.test(why) ? "template only" : undefined);
  if (shown) refusedShown++;
  if (shown && UNREACHABLE[r.kind]) errors.push(`${r.kind}: listed unreachable in check.ts but a census test shows it`);
  if (!shown && !exempt) errors.push(`${r.kind}: Refused, but no safe-cxx-census*.cpp test shows ('${r.kind}')`);
}
for (const k of Object.keys(UNREACHABLE))
  if (rows.find((r) => r.kind === k)?.status !== "Refused") errors.push(`${k}: listed unreachable in check.ts, not Refused`);

// Citations: a function a row names as Class::method must still be defined or declared in the sources.
const src = [
  "clang/lib/Sema/SemaSafeCXX.cpp",
  ...readdirSync(join(R, "clang/lib/Analysis/LifetimeSafety")).map((f) => `clang/lib/Analysis/LifetimeSafety/${f}`),
  ...readdirSync(join(R, "clang/include/clang/Analysis/Analyses/LifetimeSafety")).map(
    (f) => `clang/include/clang/Analysis/Analyses/LifetimeSafety/${f}`,
  ),
]
  .map(read)
  .join("\n");
let cited = 0;
for (const r of rows) {
  const cites = [...r.body.matchAll(/\b([A-Z]\w+)::(\w+)/g)].filter((m) => m[1] !== "std");
  if ((r.status === "Modeled" || r.status === "Merge" || r.status === "RefusedOwn") && cites.length === 0 &&
      !/\b(BanVisitor|FactsGenerator|OriginManager|AwaitFrameChecker)\b/.test(r.body))
    errors.push(`${r.kind}: ${r.status} row cites no function that does it`);
  for (const m of cites) {
    cited++;
    if (!new RegExp(`\\b${m[2]}\\s*\\(`).test(src)) errors.push(`${r.kind}: cites ${m[1]}::${m[2]}, not found`);
  }
}

const byStatus = new Map<string, number>();
for (const r of rows) byStatus.set(r.status, (byStatus.get(r.status) ?? 0) + 1);
if (errors.length) {
  for (const e of errors) console.log(e);
  console.log(`FAIL: ${errors.length} problems in the kind table`);
  process.exit(1);
}
console.log(
  `${kinds.length} kinds, ${rows.length} rows (${[...byStatus].map(([s, n]) => `${n} ${s}`).join(", ")}); ` +
    `${refusedShown} Refused shown by a census test, ${cited} citations found`,
);
