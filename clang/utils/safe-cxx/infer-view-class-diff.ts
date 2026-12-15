// Differential check of the view-class inference: Safe C++ treats a class with
// a reference or view field as if it were marked [[gsl::Pointer]]. For every
// Safe C++ lit test and spike program that marks a class of its own
// [[gsl::Pointer]], compile it as written and with the mark removed, and
// require the same diagnostics.
//
//   bun clang/utils/safe-cxx/infer-view-class-diff.ts [--filter SUBSTR] [--jobs N] [-v] [--all]
//
// --all strips every mark, inferred or not: run against a compiler without
// the inference it must report differences, which shows the comparison bites.
//
// CLANG (default build.noindex/bin/clang) is the compiler under test.
//
// A class is only compared without its mark if the compiler infers the mark
// for it (an implicit PointerAttr with no source range, which only the
// inference adds, in -ast-dump of the copy with every mark
// removed). Classes the rule does not cover (scalars only, a raw pointer only,
// [[clang::lifetime_params]], a mark with a type argument) keep the mark, and
// are listed with -v. The note that says why an unmarked class is a view class
// exists only in the copy, so it is left out of the comparison.
import { readFileSync, writeFileSync, mkdirSync, mkdtempSync, rmSync, readdirSync } from "node:fs";
import { join, resolve, dirname, basename } from "node:path";
import { tmpdir, cpus } from "node:os";

const argv = process.argv.slice(2);
const opt = (k: string) => {
  const i = argv.indexOf(k);
  return i >= 0 ? argv[i + 1] : undefined;
};
const VERBOSE = argv.includes("-v");
const FILTER = opt("--filter") ?? "";
const ALL = argv.includes("--all");
const JOBS = Number(opt("--jobs") ?? Math.max(1, Math.min(8, cpus().length - 2)));

const root = resolve(import.meta.dir, "../../..");
const build = join(root, "build.noindex");
const CLANG = process.env.CLANG ?? join(build, "bin/clang");
const SPLIT_FILE = join(build, "bin/split-file");
const clangLib = join(build, "lib/clang");
const resourceInclude = join(clangLib, readdirSync(clangLib)[0], "include");
const spikeDir = join(root, "clang/utils/safe-cxx/spike");
const sdk =
  process.platform === "darwin" ? Bun.spawnSync(["xcrun", "--show-sdk-path"]).stdout.toString().trim() : "";

const MARK = /\b(struct|class)(\s+)\[\[gsl::Pointer\]\](\s*)(\w+)/g;
// A class with lifetime parameters tracks each borrow on its own and must
// never be inferred a view class (one borrow): checked in every file that has
// one, marked or not.
const PARAMS = /\b(?:struct|class)\s+\[\[clang::lifetime_params\([^)]*\)\]\]\s*(\w+)\s*[:{]/g;
const INFERRED_NOTE = / is a view class because /;

type Out = { out: string; err: string; code: number };
async function sh(cmd: string[], cwd?: string): Promise<Out> {
  const p = Bun.spawn(cmd, { cwd, stdout: "pipe", stderr: "pipe" });
  const [out, err] = await Promise.all([new Response(p.stdout).text(), new Response(p.stderr).text()]);
  return { out, err, code: await p.exited };
}

// Files that mark a class of their own: lit tests with a -fsafe-cxx RUN line,
// and the spike programs.
function findFiles(): string[] {
  const listed = Bun.spawnSync(["git", "ls-files", "clang/test", "clang/utils/safe-cxx/spike"], { cwd: root })
    .stdout.toString()
    .split("\n");
  return listed.filter((f) => {
    if (!/\.(cpp|cc|cxx|h|hpp)$/.test(f) || f.includes("/Inputs/") || !f.includes(FILTER)) return false;
    const text = readFileSync(join(root, f), "utf8");
    MARK.lastIndex = 0;
    PARAMS.lastIndex = 0;
    if (!MARK.test(text) && !PARAMS.test(text)) return false;
    if (f.startsWith("clang/utils/safe-cxx/spike/")) return /\/spike\/(bad|good|trap)\//.test(f);
    return /RUN:.*-fsafe-cxx/.test(text);
  });
}

// split-file chunks that are system headers keep their marks: the inference
// skips system headers, as the checker does.
function systemChunkDirs(text: string): string[] {
  return [...text.matchAll(/RUN:.*?-isystem\s+%t\/(\S+)/g)].map((m) => m[1] + "/");
}

// Removes the mark from the classes named in `which` (every marked class when
// undefined), outside system chunks. Returns the new text and the names seen.
function strip(text: string, sysDirs: string[], which?: Set<string>): { text: string; names: string[] } {
  const names: string[] = [];
  const parts = text.split(/^(?=\/\/--- )/m);
  const out = parts.map((part) => {
    const header = part.match(/^\/\/--- (\S+)/);
    if (header && (sysDirs.some((d) => header[1].startsWith(d)) || part.includes("#pragma clang system_header")))
      return part;
    return part.replace(MARK, (all, kw, sp, sp2, name) => {
      if (which && !which.has(name)) return all;
      names.push(name);
      // Blanks of the same width keep every column, so diagnostics compare.
      return `${kw}${sp}${" ".repeat("[[gsl::Pointer]]".length)}${sp2}${name}`;
    });
  });
  return { text: out.join(""), names };
}

// The RUN lines of a lit test that run Safe C++, as compiler commands for the
// copy in `dir`. -verify is dropped so every diagnostic is printed.
function litCommands(file: string, text: string, dir: string, copy: string): { cmds: string[][]; split: boolean } {
  const runs: string[] = [];
  let cur = "";
  for (const line of text.split("\n")) {
    const m = line.match(/RUN:\s?(.*)$/);
    if (!m) continue;
    cur += m[1];
    if (cur.endsWith("\\")) cur = cur.slice(0, -1);
    else (runs.push(cur), (cur = ""));
  }
  const split = runs.some((r) => /split-file\s+%s\s+%t/.test(r));
  const cmds: string[][] = [];
  for (let r of runs) {
    if (!/-fsafe-cxx/.test(r) || !/%clang_cc1\b/.test(r)) continue;
    r = r.split(/\s(?:\||&&|2>&1|>)\s?/)[0].replace(/^\s*not\s+/, "");
    r = r
      .replace(/%clang_cc1\b/, `${CLANG} -cc1 -internal-isystem ${resourceInclude} -nostdsysteminc`)
      .replace(/%s\b/g, copy)
      .replace(/%S\b/g, join(root, dirname(file)))
      .replace(/%t\b/g, dir);
    if (/%[\w{]/.test(r)) continue;
    const args = r.trim().split(/\s+/).filter((a) => !/^-verify/.test(a));
    const o = args.indexOf("-o");
    if (o >= 0) args.splice(o, 2);
    cmds.push(args);
  }
  return { cmds, split };
}

function spikeFlags(text: string): string[] {
  const flags = ["-std=c++23", "-fsafe-cxx", "-w", "-isystem", join(spikeDir, "include"), "-isystem", join(root, "safe-cxx-std")];
  if (sdk) flags.push("-isysroot", sdk, "-isystem", `${sdk}/usr/include/c++/v1`);
  else flags.push("-stdlib=libc++");
  const extra = text.match(/^\/\/ flags: (.*)$/m);
  if (extra) flags.push(...extra[1].trim().split(/\s+/));
  return flags;
}

// Diagnostics as "file:line:col: kind: text", with the variant's directory
// replaced so the two copies compare equal.
function diags(stderr: string, dir: string): string[] {
  return stderr
    .split("\n")
    .filter((l) => /:\d+:\d+: (error|warning|note): /.test(l) || /^(error|warning|fatal error): /.test(l))
    .map((l) => l.split(dir).join("<dir>"));
}

// Classes whose definition in the stripped copy carries the inferred
// PointerAttr (implicit, no range: lifetime_params adds one with a range)
// directly on the record. For a class template that is its pattern: a
// template whose field types depend on T (T v) is inferred per
// specialization, where the mark covers them all, so it keeps the mark.
async function inferred(cmd: string[], names: string[]): Promise<Set<string>> {
  const got = new Set<string>();
  for (const name of new Set(names)) {
    const dump = ["-ast-dump", `-ast-dump-filter=${name}`];
    const cc1 = cmd[1] === "-cc1" ? dump : dump.flatMap((a) => ["-Xclang", a]);
    const r = await sh([...cmd, "-fsyntax-only", ...cc1]);
    const lines = r.out.split("\n");
    for (let i = 0; i < lines.length; i++) {
      const rec = lines[i].match(
        /^(.*?)(CXXRecordDecl) .* (struct|class) (\w+) definition\b/,
      );
      if (!rec || rec[4] !== name || lines[i].includes(" implicit ")) continue;
      const childIndent = rec[1].length + 2;
      for (let j = i + 1; j < lines.length; j++) {
        const k = lines[j].search(/[A-Za-z]/);
        if (k < childIndent) break;
        if (k === childIndent && /^PointerAttr \S+ <<invalid sloc>> Implicit/.test(lines[j].slice(k))) got.add(name);
      }
    }
  }
  return got;
}

type Result = { file: string; compared: number; kept: string[]; params?: number; diff?: string; error?: string };

async function checkFile(file: string): Promise<Result> {
  const text = readFileSync(join(root, file), "utf8");
  const work = mkdtempSync(join(tmpdir(), "infer-view-"));
  try {
    const isSpike = file.startsWith("clang/utils/safe-cxx/spike/");
    const sysDirs = systemChunkDirs(text);
    const all = strip(text, sysDirs);
    const paramNames = [...text.matchAll(PARAMS)].map((m) => m[1]);
    if (all.names.length === 0 && paramNames.length === 0) return { file, compared: 0, kept: [] };

    // Lays out one variant in its own directory and returns its commands.
    const variant = async (name: string, body: string): Promise<string[][]> => {
      const dir = join(work, name);
      mkdirSync(dir);
      const copy = join(dir, basename(file));
      writeFileSync(copy, body);
      if (isSpike) return [[CLANG, "--driver-mode=g++", ...spikeFlags(text), copy]];
      const { cmds, split } = litCommands(file, body, dir, copy);
      if (split) {
        const r = await sh([SPLIT_FILE, copy, dir]);
        if (r.code !== 0) throw new Error(`split-file: ${r.err}`);
      }
      return cmds;
    };
    const run = async (cmd: string[], dir: string) =>
      diags((await sh([...cmd, "-fsyntax-only", "-o", "/dev/null"])).err, dir);

    const probe = await variant("probe", all.text);
    if (probe.length === 0) return { file, compared: 0, kept: [], error: "no Safe C++ RUN line it can run" };
    const params = paramNames.length;
    const wrong = [...(await inferred(probe[0], paramNames))];
    if (wrong.length)
      return { file, compared: 0, kept: [], params, error: `class with lifetime parameters inferred a view class: ${wrong.join(", ")}` };
    const yes = ALL ? new Set(all.names) : await inferred(probe[0], all.names);
    const kept = [...new Set(all.names.filter((n) => !yes.has(n)))];
    if (yes.size === 0) return { file, compared: 0, kept, params };
    const stripped = strip(text, sysDirs, yes);
    const orig = await variant("orig", text);
    const copy = await variant("copy", stripped.text);
    for (let i = 0; i < orig.length; i++) {
      const a = await run(orig[i], join(work, "orig"));
      const b = (await run(copy[i], join(work, "copy"))).filter((l) => !INFERRED_NOTE.test(l));
      if (a.join("\n") !== b.join("\n")) {
        const onlyA = a.filter((l) => !b.includes(l)).map((l) => `  - ${l}`);
        const onlyB = b.filter((l) => !a.includes(l)).map((l) => `  + ${l}`);
        const diff = [...onlyA, ...onlyB].join("\n") || "  (same lines, different order)";
        return { file, compared: stripped.names.length, kept, params, diff };
      }
    }
    return { file, compared: stripped.names.length, kept, params };
  } catch (e) {
    return { file, compared: 0, kept: [], error: String(e) };
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}

const files = findFiles();
const results: Result[] = [];
let next = 0;
await Promise.all(
  Array.from({ length: JOBS }, async () => {
    while (next < files.length) results.push(await checkFile(files[next++]));
  }),
);
results.sort((a, b) => a.file.localeCompare(b.file));

let filesCompared = 0, classes = 0, failed = 0, keptCount = 0, paramsCount = 0;
for (const r of results) {
  if (r.error) (failed++, console.log(`ERROR ${r.file}: ${r.error}`));
  if (r.compared) (filesCompared++, (classes += r.compared));
  keptCount += r.kept.length; paramsCount += r.params ?? 0;
  if (r.diff) (failed++, console.log(`DIFF ${r.file}\n${r.diff}`));
  if (VERBOSE && r.kept.length) console.log(`kept mark (not inferred): ${r.file}: ${r.kept.join(", ")}`);
}
console.log(
  `infer-view-class-diff: ${files.length} files mark a class, ${filesCompared} files and ${classes} classes compared ` +
    `without the mark, ${keptCount} marked classes not inferred, ${paramsCount} classes with lifetime parameters checked not inferred, ${failed} failed`,
);
process.exit(failed > 0 || classes === 0 ? 1 : 0);
