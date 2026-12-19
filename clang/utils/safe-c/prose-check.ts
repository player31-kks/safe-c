// Fails on prose that puts the negation in the object ("overlaps none of", "frees nothing", "needs no X") in
// README.md and safe-c-docs/*.md. Write "doesn't overlap", "doesn't free anything", "doesn't need X" instead.
// Code blocks and `code spans` are skipped, since diagnostics and code are quoted as they are.
import { readFileSync, readdirSync } from "node:fs";
import { join } from "node:path";
const root = join(import.meta.dir, "../../..");
const RE = /\b([a-z]+(?:s|es|ed))\s+(none of|nothing|no one|no(?=\s+[a-z]))\b/gi;
const SKIP = /^(is|was|has|does|goes|says|as|this|its|yes|less|unless|across|process|access|class|address|pass|miss|press|bus|plus|thus|gas|always|sometimes|perhaps|whereas|towards|means)$/i;
const files = ["README.md", ...readdirSync(join(root, "safe-c-docs")).filter((f) => f.endsWith(".md")).map((f) => `safe-c-docs/${f}`)];
let bad = 0;
for (const f of files) {
  let inCode = false;
  readFileSync(join(root, f), "utf8").split("\n").forEach((line, i) => {
    if (/^\s*```/.test(line)) { inCode = !inCode; return; }
    if (inCode) return;
    for (const m of line.replace(/`[^`]*`/g, "``").matchAll(RE))
      if (!SKIP.test(m[1])) { bad++; console.log(`${f}:${i + 1}: "${m[0]}": write "doesn't ${m[1].replace(/e?s$/, "")} ..." instead`); }
  });
}
if (files.length < 10) { console.log(`prose: only ${files.length} files found`); process.exit(1); }
console.log(`prose: ${files.length} files, ${bad} negated objects`);
process.exit(bad ? 1 : 0);
