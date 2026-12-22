// Compares the instructions Safe C allows in inline assembly (SemaSafeCAsm.cpp)
// with LLVM's own definitions: none may access memory, branch, or use a register
// or flag that is not an operand.
//   bun clang/utils/safe-c/check-asm-table.ts <llvm-tblgen>
import { readFileSync, rmSync, mkdtempSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";

const ROOT = resolve(import.meta.dir, "../../..");
const tblgen = process.argv[2] ?? join(ROOT, "build.noindex/bin/llvm-tblgen");

// Other names for instructions LLVM lists once: each is checked as that one.
const ALIASES: Record<string, string> = {
  mvn: "orn", mneg: "msub", ubfx: "ubfm", ubfiz: "ubfm", uxtb: "ubfm", uxth: "ubfm",
  sbfx: "sbfm", sbfiz: "sbfm", sxtb: "sbfm", sxth: "sbfm", sxtw: "sbfm", bfi: "bfm", bfxil: "bfm",
};
// 'hint' covers these two and others that do write registers, so it is not looked up.
const HINTS = new Set(["nop", "yield"]);
// A barrier: LLVM marks it as having a side effect so that it is not moved.
const SIDE_EFFECT_OK = new Set(["isb"]);

const src = readFileSync(join(ROOT, "clang/lib/Sema/SemaSafeCAsm.cpp"), "utf8");
const from = src.indexOf("aarch64Insn(StringRef Name)");
const to = src.indexOf(".Default(std::nullopt)", from);
const names = new Set<string>();
for (const m of src.slice(from, to).matchAll(/\.Cases?\(([\s\S]*?),\s*Insn\{/g))
  for (const n of m[1].matchAll(/"(\w+)"/g)) names.add(n[1]);
if (from < 0 || to < 0 || names.size < 40) throw new Error(`read only ${names.size} instructions from SemaSafeCAsm.cpp`);

const dir = mkdtempSync(join(tmpdir(), "asm-table-"));
const json = join(dir, "aarch64.json");
const p = Bun.spawnSync([tblgen, "-dump-json", "-I", join(ROOT, "llvm/include"), "-I", join(ROOT, "llvm/lib/Target/AArch64"),
  join(ROOT, "llvm/lib/Target/AArch64/AArch64.td"), "-o", json]);
if (p.exitCode !== 0) throw new Error("llvm-tblgen failed: " + p.stderr.toString().slice(0, 500));
const defs = JSON.parse(readFileSync(json, "utf8"));
rmSync(dir, { recursive: true });

const byName = new Map<string, [string, any][]>();
for (const k of defs["!instanceof"].Instruction) {
  const d = defs[k];
  if (typeof d.AsmString !== "string" || d.isPseudo === 1) continue;
  const n = d.AsmString.trim().split(/[\s{]/)[0];
  // Scalable vector and matrix forms: the checker has no spelling for their registers.
  if (/\bz\d|\$Z|Pg|PNg|ZA/.test(d.AsmString.slice(d.AsmString.indexOf(n) + n.length))) continue;
  byName.set(n, [...(byName.get(n) ?? []), [k, d]]);
}
const FLAGS = ["mayLoad", "mayStore", "isBranch", "isCall", "isReturn", "isTerminator", "isBarrier", "isTrap"];
const bad: string[] = [];
let checked = 0;
for (const n of names) {
  if (HINTS.has(n)) continue;
  const found = byName.get(ALIASES[n] ?? n);
  if (!found) { bad.push(`${n}: LLVM has no such instruction; add it to ALIASES`); continue; }
  checked++;
  for (const [k, d] of found) {
    const why = FLAGS.filter((f) => d[f] === 1);
    if (d.hasSideEffects === 1 && !SIDE_EFFECT_OK.has(n)) why.push("hasSideEffects");
    for (const r of [...(d.Defs ?? []), ...(d.Uses ?? [])]) why.push("uses " + r.def);
    if (why.length) bad.push(`${n} (${k}): ${why.join(", ")}`);
  }
}
console.log(`asm table: ${names.size} instructions, ${checked} compared with LLVM's definitions, ${bad.length} bad`);
for (const b of bad) console.log("  " + b);
if (bad.length || checked + HINTS.size !== names.size) process.exit(1);
