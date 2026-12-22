// The C in the docs compiles as they say: every example in safe-c-docs/examples.md gives the error printed
// under it (or none, under "Code that compiles"), the program there builds and runs, the editor bug gives the error shown, and each
// program in try/ gives the errors written under its lines.
//   bun clang/utils/safe-c/docs-check.ts      (SAFEC= another compiler)
import { readFileSync, writeFileSync, mkdtempSync } from "fs";
import { join } from "path";
import { tmpdir } from "os";
const root = join(import.meta.dir, "../../..");
const cc = process.env.SAFEC || join(root, "build.noindex/bin/clang");
const sdk = process.platform === "darwin" ? Bun.spawnSync(["xcrun", "--show-sdk-path"]).stdout.toString().trim() : "";
const sys = sdk ? ["-isysroot", sdk] : [];
const dir = mkdtempSync(join(tmpdir(), "docs-"));
const norm = (s: string) => s.replace(/\s+/g, " ").trim();
const bare = (e: string) => norm(e).replace(/ on line \d+/g, "");
// A quote may leave the error's code out; one it gives must be right.
const same = (got: string, quote: string) => got === quote || got.replace(/ \[SC\d{4}\]$/, "") === quote;
let bad = 0, n = 0;
const compile = (name: string, src: string, extra: string[] = []) => {
  const f = join(dir, name);
  writeFileSync(f, src);
  const r = Bun.spawnSync([cc, "-fsafe-c", ...sys, "-I", join(root, "safe-c-std"), "-fsyntax-only", f, ...extra]);
  return (r.stderr.toString().match(/error: .*/g) ?? []).map((e) => e.slice(7));
};
const report = (what: string, ok: boolean, detail: string) => {
  n++;
  if (!ok) { bad++; console.log(`FAIL ${what}: ${detail}`); }
};

// examples.md: the shared declarations, the code that compiles, then each example and its error.
// "Whole programs" is checked separately, below.
const [ex, whole] = readFileSync(join(root, "safe-c-docs/examples.md"), "utf8").split("\n## Whole programs\n");
if (!whole) throw new Error("examples.md has no \"Whole programs\"");
const blocks = [...ex.matchAll(/```(c?)\n([\s\S]*?)```/g)].map((m) => ({ c: m[1] === "c", text: m[2], at: m.index! }));
const heads = [...ex.matchAll(/^##+ (.*)$/gm)].map((m) => ({ title: m[1], at: m.index! }));
const under = (at: number) => heads.filter((h) => h.at < at).pop()?.title ?? "";
const pre = "#include <stdlib.h>\n#include <string.h>\n#include <signal.h>\n#include <stdio.h>\n";
const shared = blocks[0].text;
for (let i = 1; i < blocks.length; i++) {
  const b = blocks[i];
  if (!b.c) continue;
  const title = under(b.at);
  const next = blocks[i + 1] && !blocks[i + 1].c ? blocks[i + 1].text : "";
  // Statements, not declarations (the text and container examples): put them in a function.
  // (The text example is statements: it goes in a function.)
  const fragment = /^long total/.test(b.text);
  const body = /#include/.test(b.text)
    ? b.text.replace(/((?:#.*\n)+)/, "$1int f(void) {\n") + "return 0;\n}\n"
    : fragment ? `#include "text.h"\nint f(struct str csv) {\n${b.text}\nreturn (int)total;\n}\n` : b.text;
  const errors = compile(`ex${i}.c`, pre + shared + body);
  if (title === "Code that compiles" || !next.includes("error:")) {
    report(`examples.md: ${title}`, errors.length === 0, errors[0] ?? "");
    continue;
  }
  // The whole message, word for word; only line numbers are left out of the docs.
  const want = norm(next.replace(/^error: /, ""));
  const ok = errors.some((e) => same(bare(e), want));
  report(`examples.md: ${title}`, ok, `wanted "${want}", got ${JSON.stringify(errors.map(bare))}`);
}

// Whole programs: the editor bug, planted in safe-c-std/programs/edit.c, gives the error and notes the page shows.
{
  const blocks = [...whole.matchAll(/```(\w*)\n([\s\S]*?)```/g)];
  const enter = "case '\\n':";
  const bug = blocks.find((m) => m[1] === "c" && m[2].includes(enter))?.[2] ?? "";
  const shown = blocks.find((m) => m[2].startsWith("$ safecc edit.c"))?.[2] ?? "";
  const planted = bug.slice(bug.indexOf(enter)).trimEnd().split("\n").map((l) => "  " + l).join("\n") + "\n    break;";
  const src = readFileSync(join(root, "safe-c-std/programs/edit.c"), "utf8");
  const line = `  case '\\n': replace(e, e->cursor, 0, STR("\\n")); break;`;
  const once = src.split(line).length === 2;
  const f = join(dir, "edit.c");
  writeFileSync(f, src.replace(line, planted));
  const r = Bun.spawnSync([cc, "-fsafe-c", ...sys, "-I", join(root, "safe-c-std/programs"), "-fsyntax-only", "edit.c"], { cwd: dir });
  const diag = (t: string) => [...t.matchAll(/^\S*edit\.c:\d+:\d+: (?:error|note): .*$/gm)].map((m) => m[0].replace(/^\S*edit\.c/, "edit.c"));
  const got = diag(r.stderr.toString()), want = diag(shown);
  report("examples.md: the editor bug", once && want.length > 0 && got.length === want.length && got.every((g, i) => same(g, want[i])),
    once ? JSON.stringify(got) : "edit.c has no single Enter line to plant the bug at");
}

// Whole programs: the program builds and runs, and each error it shows is what the compiler says.
const rb = [...whole.matchAll(/```c\n([\s\S]*?)```/g)].map((m) => m[1]);
const prog = rb.find((b) => b.includes("int main"))!;
{
  const f = join(dir, "readme.c");
  writeFileSync(f, prog);
  writeFileSync(join(dir, "people.json"), '[{"name":"Ada"},{"name":"Linus"}]');
  const b = Bun.spawnSync([cc, "-fsafe-c", ...sys, "-I", join(root, "safe-c-std"), f, "-o", join(dir, "readme")]);
  const run = b.exitCode === 0 ? Bun.spawnSync([join(dir, "readme")], { cwd: dir }) : null;
  report("examples.md: the program", !!run && run.stdout.toString() === "Ada\nLinus\n", b.stderr.toString().slice(0, 200) || run?.stdout.toString() || "");
}
const errs = rb.find((b) => b.includes("// error:"))!;
for (const part of errs.split(/\n\s*\n/)) {
  const code = part.split("\n").filter((l) => !l.startsWith("//")).join("\n");
  const want = norm(part.split("\n").filter((l) => l.startsWith("//")).map((l) => l.slice(2)).join(" ")).replace(/^error: /, "");
  const fn = code.includes("person") ? `double f(struct json *j, size_t person) {\n${code}\n}\n` : `int f(struct json *j, struct str text) {\n${code}\n}\n`;
  const got = compile("readme_err.c", `#include "json.h"\n${fn}`);
  report(`examples.md: "${want.slice(0, 40)}..."`, got.some((e) => same(bare(e), bare(want))), JSON.stringify(got.map(bare)));
}
// try/: each "// error:" comment is the compiler's error for the line above it, in order, line numbers
// included; overflow.c compiles and stops at the bad read.
for (const name of ["use_after_free", "leak", "double_free", "struct_leaks"]) {
  const f = join(root, "try", name + ".c");
  const lines = readFileSync(f, "utf8").split("\n");
  // Each comment: its text and the code line it sits under (1-based).
  const want: { under: number; text: string }[] = [];
  lines.forEach((l, i) => {
    if (!/^\s*\/\/ error: /.test(l)) return;
    let j = i + 1, text = l.replace(/^\s*\/\/ error: /, "");
    while (j < lines.length && /^\s*\/\/ (?!error:)/.test(lines[j])) text += " " + lines[j++].replace(/^\s*\/\/ /, "");
    want.push({ under: i, text: norm(text) });
  });
  const r = Bun.spawnSync([cc, "-fsafe-c", ...sys, "-fsyntax-only", f]);
  const got = [...r.stderr.toString().matchAll(/^[^\n]*?:(\d+):\d+: error: (.*)$/gm)];
  const ok = got.length === want.length && got.every((g, k) => same(norm(g[2]), want[k].text) && +g[1] === want[k].under);
  report(`try/${name}.c`, ok, `wanted ${JSON.stringify(want)}, got ${JSON.stringify(got.map((g) => g[1] + ": " + g[2]))}`);
}
{
  const exe = join(dir, "overflow");
  const b = Bun.spawnSync([cc, "-fsafe-c", ...sys, join(root, "try/overflow.c"), "-o", exe]);
  const run = b.exitCode === 0 ? Bun.spawnSync([exe]) : null;
  report("try/overflow.c", run?.signalCode === "SIGTRAP", b.stderr.toString().slice(0, 200) || String(run?.exitCode));
}
console.log(`docs: ${n - bad} of ${n} as the docs say`);
// A parser that stops matching would check fewer; 24 today.
if (n < 24) { console.log(`only ${n} checked, expected at least 24`); bad++; }
process.exit(bad ? 1 : 0);
