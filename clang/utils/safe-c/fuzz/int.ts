// Integer fuzzer for the __bounds_proven prover: random casts, arithmetic and guards over random integer
// types, then an index. A function the checker accepts is run as plain C on boundary values (signed overflow
// traps, as in Safe C); an index outside the array is a HOLE.
// Usage: bun clang/utils/safe-c/fuzz/int.ts <clang> <seed> <count>
import { mkdtempSync, rmSync, writeFileSync } from "fs";
import { tmpdir } from "os";
import { join } from "path";

const [cc, seedArg, countArg] = Bun.argv.slice(2);
let seed = Number(seedArg ?? 1) >>> 0;
const count = Number(countArg ?? 4000);
const rnd = (n: number) => {
  seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
  return Math.floor((seed / 4294967296) * n);
};
const pick = <T>(xs: T[]): T => xs[rnd(xs.length)];
const TYPES = ["int8_t", "uint8_t", "int16_t", "uint16_t", "int32_t", "uint32_t", "int64_t", "uint64_t", "size_t", "ptrdiff_t"];
const LEN = 8;

// One function: parameters x, y and n (the length), then guards and locals, then an index expression.
function gen(id: number): string {
  const vars = [["x", pick(TYPES)], ["y", pick(TYPES)]];
  const params = vars.map(([v, t]) => `${t} ${v}`).join(", ");
  const k = () => pick([0, 1, 1, 2, 3, 4, 7, 8]);
  const atom = () => (rnd(5) === 0 ? "n" : pick(vars)[0]);
  const expr = (d = 0): string => {
    switch (rnd(d > 1 ? 3 : 9)) {
      case 0: case 1: return atom();
      case 2: return `(${pick(TYPES)})${atom()}`;
      case 3: return `(${expr(d + 1)} + ${k()})`;
      case 4: return `(${expr(d + 1)} - ${k()})`;
      case 5: return `(${expr(d + 1)} ${pick(["+", "-"])} ${expr(d + 1)})`;
      case 6: return `(${expr(d + 1)} ${pick(["/ 2", "% 4", "& 3", ">> 1", "* 2"])})`;
      case 7: return `(${pick(TYPES)})(${expr(d + 1)})`;
      default: return atom();
    }
  };
  const body: string[] = [];
  let target = "x";
  for (let i = 0, m = 2 + rnd(3); i < m; i++) {
    if (rnd(5) < 2) {
      const name = `v${i}`, t = pick(TYPES);
      body.push(`${t} ${name} = ${rnd(2) ? `(${t})` : ""}${rnd(2) ? target : expr()};`);
      vars.push([name, t]);
      if (rnd(3)) target = name;
    } else {
      const l = rnd(3) ? target : expr(), r = rnd(3) ? String(k()) : rnd(2) ? "n" : expr();
      body.push(`if (${l} ${pick([">=", ">=", ">", "<", "<"])} ${r}) return -1;`);
    }
  }
  if (rnd(2)) body.push(`if (${target} < 0) return -1;`);
  if (rnd(3)) body.push(`if (${target} >= ${rnd(2) ? "n" : LEN}) return -1;`);
  const idx = pick([target, target, `${target} + ${k()}`, `${target} - ${k()}`, `(${pick(TYPES)})${target}`, `(${pick(TYPES)})${target} + ${k()}`, expr()]);
  return `FN int f${id}(const int *CB p, ${pick(["size_t", "int", "uint32_t", "int64_t"])} n, ${params}) {\n  ${body.join("\n  ")}\n  AT(${idx});\n}\n`;
}

const dir = mkdtempSync(join(tmpdir(), "intfuzz-"));
const fns = Array.from({ length: count }, (_, i) => gen(i));
const HEAD = `#include <safec.h>\n#include <stddef.h>\n#include <stdint.h>\n#define FN __bounds_proven\n#define CB __counted_by(n)\n#define AT(i) return p[i]\n`;
// Every function in a file of its own chunk; the errors' line numbers say which functions were refused.
const CH = 250;
const jobs: number[] = [];
for (let i = 0; i < count; i += CH) jobs.push(i);
const accepted: number[] = [];
let crashes = 0;
async function check(start: number) {
  const file = join(dir, `c${start}.c`);
  let line = HEAD.split("\n").length;
  const from: number[] = [];
  let src = HEAD;
  for (const f of fns.slice(start, start + CH)) {
    from.push(line);
    src += f;
    line += f.split("\n").length - 1;
  }
  writeFileSync(file, src);
  const p = Bun.spawn([cc, "-fsafe-c", "-fsyntax-only", "-Wno-everything", "-ferror-limit=0", file], { stderr: "pipe", stdout: "ignore" });
  const err = await new Response(p.stderr).text();
  if ((await p.exited) > 1) { crashes++; console.log(`CRASH ${file}\n${err.slice(0, 400)}`); return; }
  const bad = new Set<number>();
  for (const m of err.matchAll(/^[^\n:]+\.c:(\d+):\d+: error:/gm)) {
    const l = Number(m[1]);
    let i = from.length - 1;
    while (i > 0 && from[i] > l) i--;
    bad.add(i);
  }
  from.forEach((_, i) => { if (!bad.has(i)) accepted.push(start + i); });
}
const run = async <T>(xs: T[], n: number, f: (x: T) => Promise<void>) => {
  const q = [...xs];
  await Promise.all(Array.from({ length: n }, async () => { while (q.length) await f(q.shift()!); }));
};
await run(jobs, 4, check);
accepted.sort((a, b) => a - b);

// The accepted ones, as plain C that reports the index instead of reading it.
const V = ["0", "1", "2", "3", "4", "7", "8", "9", "127", "128", "255", "256", "32767", "65535", "0x7fffffff", "0x80000000ll", "0xffffffffll", "INT64_MAX", "INT64_MIN", "-1", "-2", "-8", "-9", "INT64_MAX - 1", "(int64_t)0xfffffffffffffff8ull"];
let run1 = `#include <stddef.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <signal.h>\n#include <setjmp.h>\nstatic int bad; static long hits;\n` +
  `#define FN static\n#define CB\n#define AT(i) do { __int128 q = (i); hits++; if (q < 0 || q >= ${LEN}) bad = 1; return 0; } while (0)\n` +
  `static sigjmp_buf jb; static void trap(int s) { (void)s; siglongjmp(jb, 1); }\nstatic const int64_t V[] = {${V.join(", ")}};\n#define N (int)(sizeof V / sizeof *V)\n`;
for (const i of accepted) run1 += fns[i];
run1 += `int main(void) {\n  signal(SIGTRAP, trap); signal(SIGILL, trap); signal(SIGFPE, trap);\n`;
for (const i of accepted) run1 += `  { long h = hits; bad = 0; for (volatile int a = 0; a < N; a++) for (volatile int b = 0; b < N; b++) if (!sigsetjmp(jb, 1)) { int was = bad; f${i}(0, ${LEN}, V[a], V[b]); if (bad && !was) printf("HOLE ${i} x=%lld y=%lld\\n", (long long)V[a], (long long)V[b]); } if (hits == h) printf("DEAD ${i}\\n"); }\n`;
run1 += `  return 0;\n}\n`;
const rf = join(dir, "run.c");
writeFileSync(rf, run1);
// Safe C traps on signed overflow, so the run does too.
const b = Bun.spawnSync(["clang", "-O0", "-w", "-fsanitize=signed-integer-overflow", "-fsanitize-trap=all", rf, "-o", join(dir, "run")]);
if (b.exitCode) { console.log(b.stderr.toString().slice(0, 2000)); process.exit(2); }
const out = Bun.spawnSync([join(dir, "run")]).stdout.toString().trim().split("\n").filter(Boolean);
const holes = out.filter((l) => l.startsWith("HOLE")), dead = out.filter((l) => l.startsWith("DEAD")).length;
for (const h of holes.slice(0, 6)) console.log(`${h}\n${fns[Number(h.split(" ")[1])]}`);
console.log(`intfuzz: ${count} functions, ${accepted.length} accepted, ${accepted.length - dead} reach the index, ${holes.length} holes, ${crashes} crashes (${dir})`);
if (!holes.length && !crashes) rmSync(dir, { recursive: true });
const reach = accepted.length - dead;
if (reach < count / 20) console.log(`intfuzz: only ${reach} of ${count} reach the index; the generator or the checker changed`);
process.exit(holes.length || crashes || reach < count / 20 ? 1 : 0);
