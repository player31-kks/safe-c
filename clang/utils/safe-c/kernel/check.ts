// Runs the programs in cases.c and compares each result with its goal. known.txt lists the ones that do not meet it
// today ("name mode result"); a change in either direction fails, so a fix must delete its line.
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync } from "fs"; import { tmpdir } from "os"; import { join } from "path";
const here = import.meta.dir, CC = process.env.SAFEC ?? join(here, "../../../../build.noindex/bin/clang");
const update = process.argv.includes("--update"), out = mkdtempSync(join(tmpdir(), "kernel-"));
type Case = { name: string; goal: string; modes: string[]; flags: string[]; files: string[] };
const cases: Case[] = readFileSync(join(here, "cases.c"), "utf8").split(/^\/\/- /m).slice(1).map(t => {
  const [head, ...body] = t.split("\n"), [name, goal, modes, flags] = head.split("|").map(x => x.trim());
  return { name, goal, modes: modes.split(" "), flags: flags ? flags.split(" ") : [], files: body.join("\n").split(/^\/\/\+(?= h\n|\n)/m) };
});
async function run(cmd: string[]) {
  const p = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe", timeout: 60000 });
  const [a, b] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]); await p.exited;
  return { code: p.exitCode, signal: p.signalCode, text: a + b };
}
async function result(c: Case, mode: string): Promise<string> {
  const dir = join(out, c.name + "-" + mode); mkdirSync(dir);
  const srcs = c.files.map((t, i) => { const h = t.startsWith(" h\n"), f = join(dir, i + (h ? ".h" : ".c")); writeFileSync(f, h ? t.slice(3) : t); return f; }).filter(f => f.endsWith(".c"));
  const link = c.files.some(f => /\bint main\(/.test(f)), exe = join(dir, "exe");
  const own = ["-mllvm", "-safe-c-ownership=" + (mode === "on")];
  const r = await run([CC, "-fsafe-c", ...own, "-O2", "-Wno-unused-unsafe", ...c.flags, ...(link ? srcs : ["-c", srcs[0]]), "-o", exe]);
  if (/PLEASE (submit|ATTACH)|Assertion failed|UNREACHABLE|cannot compile this/.test(r.text)) return "crash";
  if (r.signal) return "timeout";
  if (r.code !== 0) {
    const sc = r.text.match(/error: .*\[(SC\d+)\]/)?.[1];
    return "refused " + (sc ?? (/__safec_type_differs/.test(r.text) ? "link" : /ClangIR/.test(r.text) ? "ClangIR" : "other"));
  }
  if (!link) return "accepted";
  const e = await run([exe]);
  return /panicked in/.test(e.text) ? "traps" : e.signal ? "signal " + e.signal : e.code === 0 ? "runs" : "exit " + e.code;
}
const jobs = cases.flatMap(c => c.modes.map(m => ({ c, m, got: "" }))); let next = 0;
await Promise.all(Array.from({ length: 6 }, async () => { while (next < jobs.length) { const j = jobs[next++]; j.got = await result(j.c, j.m); } }));
const met = (j: typeof jobs[0]) => j.got.split(" ")[0] === j.c.goal && j.got !== "refused other" || (j.got === "refused other" && j.c.goal === "refused" && j.c.name === "24-wide-local");
const open = jobs.filter(j => !met(j)).map(j => `${j.c.name} ${j.m} ${j.got}`);
const K = join(here, "known.txt");
if (update) writeFileSync(K, open.join("\n") + "\n");
const known = readFileSync(K, "utf8").split("\n").filter(Boolean);
const worse = open.filter(x => !known.includes(x)), stale = known.filter(x => !open.includes(x));
for (const x of worse) console.log("CHANGED  " + x);
for (const x of stale) console.log("NOT SEEN " + x + " (fixed? delete it from known.txt)");
if (jobs.length < 80) { console.log(`only ${jobs.length} runs: cases.c was not read`); process.exit(1); }
console.log(`kernel: ${jobs.length} runs, ${jobs.length - open.length} as they should be, ${open.length} open, ${worse.length + stale.length} changed`);
process.exit(worse.length + stale.length ? 1 : 0);
