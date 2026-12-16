// respell.ts: the respelling gate. Every spike/bad/ program is a known-unsafe
// program Safe C++ refuses. This tool rewrites each one into equivalent
// spellings (a lambda around a call, a type alias, std::invoke, a one-field
// box, a helper function, a class derived from the std type, a namespace alias,
// operator-call syntax, a template, a same-type cast...) and checks every
// mutant is still refused. A rule keyed on how code is spelled, not on what it
// means, shows up as a mutant that is accepted and then fails under ASan.
//
//   bun respell.ts                 run, print the table per transform
//   bun respell.ts --check         gate: exit 1 on any HOLE or compiler crash,
//                                  or when fewer than --min-valid mutants were checked
//   --sample N     programs per transform (default 400, chosen by a stable hash; 0 = all).
//                  The default runs about 8,000 mutants in about 20 minutes on 10 cores.
//   --only T,T     transforms to run          --filter S   bad/ programs whose name contains S
//   --files F...   judge these files instead of bad/ (for the gate audit)
//   --jobs N       parallel compiles (default 9)   --out DIR   holes and mutants (default a tmp dir)
//   --min-valid N  minimum valid mutants for --check (default 1500, or 1 with --files)
//   --cxx PATH     the Safe C++ clang++ (default build.noindex/bin/clang++)
//
// Verdicts per mutant:
//   INVALID      not C++ without -fsafe-cxx, even after dropping the sites the errors point at
//   REFUSED      -fsafe-cxx refuses it (same = the "// expect:" text is still in an error)
//   ACCEPT-CLEAN accepted; the plain ASan/UBSan build reports no error
//   ACCEPT-TRAP  accepted; ASan reports an error and the Safe C++ build traps first
//   UNRUNNABLE   accepted but no binary or no main to run
//   HOLE         accepted; ASan reports an error and the Safe C++ build does not trap
//   CRASH        the compiler crashed
//
// Mutation sites are found with a small tokenizer, not the AST. A site the
// tokenizer gets wrong produces a mutant that is not valid C++; the plain
// compile catches that, the sites its errors point at are dropped, and the
// mutant is retried. A wrong site can never produce a false HOLE: a HOLE is an
// accepted program with a real memory error, whatever its spelling.

import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, readdirSync, existsSync, copyFileSync } from "fs";
import { tmpdir } from "os";
import { join, resolve, basename } from "path";
import { createHash } from "crypto";

const DIR = import.meta.dir;
const REPO = resolve(DIR, "../../../..");
const SPIKE = resolve(DIR, "../spike");
const argv = process.argv.slice(2);
const flag = (f: string) => argv.includes(f);
const opt = (f: string) => { const i = argv.indexOf(f); return i >= 0 ? argv[i + 1] : undefined; };
const CXX = opt("--cxx") ?? join(REPO, "build.noindex/bin/clang++");
const REFCXX = "/usr/bin/clang++";
const SDK = Bun.spawnSync(["xcrun", "--show-sdk-path"]).stdout.toString().trim();
const FLAGS = ["-std=c++23", "-w", "-fno-color-diagnostics", "-isystem", join(SPIKE, "include"), "-isystem", join(REPO, "safe-cxx-std"),
  ...(SDK ? ["-isysroot", SDK, "-isystem", `${SDK}/usr/include/c++/v1`] : ["-stdlib=libc++"])];
// The reference build: ASan + UBSan as holes/judge.sh, minus what Safe C++ defines (wrapping overflow, saturating casts).
const REF = ["-g", "-O0", "-fsanitize=address,undefined", "-fno-sanitize=signed-integer-overflow,float-cast-overflow",
  "-fno-sanitize-recover=all", "-D__unsafe="];
const JOBS = Number(opt("--jobs") ?? 9);
const SAMPLE = Number(opt("--sample") ?? 400);
const ONLY = opt("--only")?.split(",");
const FILTER = opt("--filter");
const filesArg = argv.includes("--files") ? argv.slice(argv.indexOf("--files") + 1).filter(a => !a.startsWith("--")) : undefined;
const MIN_VALID = Number(opt("--min-valid") ?? (filesArg ? 1 : 1500));
const OUT = resolve(opt("--out") ?? mkdtempSync(join(tmpdir(), "respell-")));
const CRASH_RE = /PLEASE submit|Assertion failed|UNREACHABLE|frontend command failed|Stack dump/;

// ---------- tokenizer ----------
type Tok = { s: string; k: "id" | "num" | "str" | "p"; a: number; b: number };
const PUNCT = ["...", "->*", "<<=", ">>=", "<=>", "::", "->", ".*", "++", "--", "&&", "||", "==", "!=", "<=", ">=",
  "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", "##"];
function tokenize(src: string): { toks: Tok[]; incEnd: number } {
  const toks: Tok[] = []; let i = 0, incEnd = 0, bol = true;
  while (i < src.length) {
    const c = src[i];
    if (c === "\n") { bol = true; i++; continue; }
    if (c === " " || c === "\t" || c === "\r") { i++; continue; }
    if (c === "/" && src[i + 1] === "/") { while (i < src.length && src[i] !== "\n") i++; continue; }
    if (c === "/" && src[i + 1] === "*") { const e = src.indexOf("*/", i + 2); i = e < 0 ? src.length : e + 2; continue; }
    if (c === "#" && bol) { // preprocessor line, with continuations
      const st = i; while (i < src.length && !(src[i] === "\n" && src[i - 1] !== "\\")) i++;
      if (/^#\s*include/.test(src.slice(st, i))) incEnd = i;
      continue;
    }
    bol = false;
    const st = i;
    if (/[A-Za-z_]/.test(c)) {
      while (i < src.length && /\w/.test(src[i])) i++;
      // raw and prefixed string literals
      if (src[i] === '"' && /^(R|u8R|uR|UR|LR)$/.test(src.slice(st, i))) {
        const d = src.slice(i + 1, src.indexOf("(", i)); const e = src.indexOf(")" + d + '"', i); i = e + d.length + 2;
        toks.push({ s: src.slice(st, i), k: "str", a: st, b: i }); continue;
      }
      if ((src[i] === '"' || src[i] === "'") && /^(u8|u|U|L)$/.test(src.slice(st, i))) { i = skipQuoted(src, i); toks.push({ s: src.slice(st, i), k: "str", a: st, b: i }); continue; }
      toks.push({ s: src.slice(st, i), k: "id", a: st, b: i }); continue;
    }
    if (/[0-9]/.test(c) || (c === "." && /[0-9]/.test(src[i + 1]))) {
      while (i < src.length && (/[\w.']/.test(src[i]) || ((src[i] === "+" || src[i] === "-") && /[eEpP]/.test(src[i - 1])))) i++;
      toks.push({ s: src.slice(st, i), k: "num", a: st, b: i }); continue;
    }
    if (c === '"' || c === "'") { i = skipQuoted(src, i); toks.push({ s: src.slice(st, i), k: "str", a: st, b: i }); continue; }
    const p = PUNCT.find(p => src.startsWith(p, i)) ?? c;
    i += p.length; toks.push({ s: p, k: "p", a: st, b: i });
  }
  return { toks, incEnd };
}
function skipQuoted(src: string, i: number): number {
  const q = src[i++]; while (i < src.length && src[i] !== q) { if (src[i] === "\\") i++; i++; } return i + 1;
}

// ---------- structure ----------
type Decl = { stmt: number; ts: number; te: number; name: number; init: "=" | "(" | "{" | ""; ia: number; ib: number; multi: boolean; isStatic: boolean; scopeEnd: number; fn: number };
type Stmt = { kind: "expr" | "decl" | "return" | "rangefor" | "other"; a: number; b: number; fn: number; block: number; decl?: Decl };
type Fn = { open: number; close: number; lambda: boolean; topLevel: boolean; declStart: number; params: { ts: number; te: number; name: number }[]; nameTok: number; isTemplate: boolean };
const CTRL = new Set(["if", "for", "while", "switch", "catch"]);
const KW_NOT_TYPE = new Set(["return", "co_return", "co_await", "co_yield", "throw", "delete", "new", "goto", "break", "continue", "case", "default",
  "using", "typedef", "static_assert", "else", "do", "try", "if", "for", "while", "switch", "sizeof", "this", "true", "false", "nullptr", "operator", "template", "struct", "class", "union", "enum", "namespace"]);
const CV = new Set(["const", "volatile"]);
const STORAGE = new Set(["static", "constexpr", "thread_local", "inline", "register", "constinit", "extern", "mutable"]);

class Prog {
  toks: Tok[]; incEnd: number; match: number[] = []; parent: number[] = []; kind: Record<number, string> = {};
  fns: Fn[] = []; stmts: Stmt[] = []; decls: Decl[] = [];
  constructor(public src: string) {
    ({ toks: this.toks, incEnd: this.incEnd } = tokenize(src));
    const st: number[] = [];
    for (let i = 0; i < this.toks.length; i++) {
      this.parent[i] = st.length ? st[st.length - 1] : -1; this.match[i] = -1;
      const s = this.toks[i].s;
      if (s === "(" || s === "[" || s === "{") st.push(i);
      else if (s === ")" || s === "]" || s === "}") { const o = st.pop(); if (o === undefined) throw new Error("unbalanced"); this.match[o] = i; this.match[i] = o; }
    }
    if (st.length) throw new Error("unbalanced");
    for (let i = 0; i < this.toks.length; i++) if (this.toks[i].s === "{") this.kind[i] = this.classify(i);
    for (let i = 0; i < this.toks.length; i++) if (this.kind[i] === "func" || this.kind[i] === "lambda") this.addFn(i);
  }
  t(i: number) { return this.toks[i]?.s ?? ""; }
  ctx(i: number): string { let p = this.parent[i]; while (p >= 0 && this.t(p) !== "{") p = this.parent[p]; return p < 0 ? "top" : this.kind[p]; }
  classify(i: number): string {
    const pc = this.ctx(i);
    // a class head: struct/class/union/enum/namespace before the brace, with no ; { } ( ) = in between
    for (let j = i - 1; j >= 0 && j > i - 60; j--) {
      const s = this.t(j);
      if (s === "struct" || s === "class" || s === "union") return j > 0 && this.t(j - 1) === "enum" ? "enum" : "class";
      if (s === "enum") return "enum";
      if (s === "namespace" || (s === "extern" && this.toks[j + 1]?.k === "str")) return "ns";
      if (s === ";" || s === "{" || s === "}" || s === ")" || s === "=" || s === "(" || s === "]") break;
      if (s === ">") { let d = 0, k = j; for (; k >= 0; k--) { if (this.t(k) === ">") d++; else if (this.t(k) === "<" && --d === 0) break; else if (";{}".includes(this.t(k))) break; } if (d === 0) j = k; else break; }
    }
    let j = i - 1;
    // trailing specifiers between ) and the body
    while (j >= 0) {
      const s = this.t(j);
      if (["const", "noexcept", "override", "final", "mutable", "constexpr", "volatile", "&", "&&"].includes(s)) { j--; continue; }
      if (s === ")" && this.t(this.match[j] - 1) === "noexcept") { j = this.match[j] - 2; continue; }
      break;
    }
    // trailing return type: ) -> T {
    for (let k = j; k >= 0 && k > j - 30; k--) {
      const s = this.t(k);
      if (s === "->" && this.t(k - 1) === ")") { j = k - 1; break; }
      if (s === ";" || s === "{" || s === "}" || s === "=" || s === "(" || s === ")" && k !== j) break;
    }
    const s = this.t(j);
    if (s === ")") {
      const o = this.match[j], before = this.t(o - 1);
      if (CTRL.has(before)) return "block";
      if (before === "]") return "lambda";
      if (before === "(" || before === "," || before === "=") return "init";
      if (pc === "block" || pc === "func" || pc === "lambda") return this.toks[o - 1]?.k === "id" && this.isCtorInit(o - 1) ? "init" : "init";
      return "func";
    }
    if (s === "]" && pc !== "class" && pc !== "top" && pc !== "ns") return "lambda";
    if (s === "else" || s === "do" || s === "try") return "block";
    if (s === ";" || s === "}" || s === "{" || s === ":") return pc === "block" || pc === "func" || pc === "lambda" ? "block" : pc === "top" || pc === "ns" ? "init" : "init";
    return "init";
  }
  isCtorInit(_: number) { return false; }
  addFn(open: number) {
    const lambda = this.kind[open] === "lambda";
    let j = open - 1, nameTok = -1, params: Fn["params"] = [];
    // find the parameter list
    let k = j; while (k >= 0 && this.t(k) !== ")") k--;
    if (k >= 0) {
      if (!lambda) {
        // skip a ctor init list ") : a(b), c{d} {" back to the parameter list
        let m = k, guard = 0;
        while (guard++ < 40) {
          const o = this.match[m]; let p = o - 1;
          if (this.t(p) === "noexcept") break;
          if (this.toks[p]?.k === "id" && (this.t(p - 1) === ":" || this.t(p - 1) === ",") && this.ctx(p) !== "block") {
            // could be an init list entry; walk to the param list
            let q = p - 2; while (q >= 0 && this.t(q) !== ")" ) q--; if (q < 0) break; m = q; continue;
          }
          break;
        }
        k = m;
      }
      const o = this.match[k]; nameTok = o - 1;
      let cur: number[] = [];
      const flush = () => {
        if (!cur.length) return;
        let e = cur.length; const eq = cur.findIndex(x => this.t(x) === "=" && this.parent[x] === o); if (eq >= 0) e = eq;
        const nm = cur[e - 1];
        if (e >= 2 && this.toks[nm].k === "id" && !CV.has(this.t(nm))) params.push({ ts: cur[0], te: nm, name: nm });
        cur = [];
      };
      for (let x = o + 1; x < k; x++) { if (this.t(x) === "," && this.parent[x] === o) flush(); else cur.push(x); }
      flush();
    }
    const topLevel = !lambda && ["top", "ns"].includes(this.ctx(open));
    // the declaration start: back from the name to ; } { at the same level
    let ds = nameTok;
    while (ds > 0 && ![";", "}", "{"].includes(this.t(ds - 1))) ds--;
    if (ds > 0 && this.t(ds - 1) === "}" && ds - 1 > 0 && this.t(ds) === ";") ds++;
    const isTemplate = this.t(ds) === "template";
    this.fns.push({ open, close: this.match[open], lambda, topLevel, declStart: ds, params, nameTok, isTemplate });
    this.parseBlock(open, this.fns.length - 1);
  }
  parseBlock(open: number, fn: number) {
    let i = open + 1; const end = this.match[open];
    while (i < end) i = this.parseStmt(i, fn, open, end);
  }
  // returns the index after the statement
  parseStmt(i: number, fn: number, block: number, end: number): number {
    const s = this.t(i);
    if (s === "{") { this.parseBlock(i, fn); return this.match[i] + 1; }
    if (s === ";") return i + 1;
    if (s === "case") { while (i < end && !(this.t(i) === ":" )) i++; return i + 1; }
    if (s === "default" && this.t(i + 1) === ":") return i + 2;
    if (this.toks[i].k === "id" && this.t(i + 1) === ":" && !KW_NOT_TYPE.has(s) && s !== "public") return i + 2;
    if (s === "if" || s === "while" || s === "switch" || s === "for" || s === "catch") {
      let p = i + 1; if (this.t(p) === "constexpr" || this.t(p) === "!" || this.t(p) === "consteval") p++;
      if (this.t(p) !== "(") return this.simple(i, fn, block, end);
      const pc = this.match[p];
      if (s === "for") {
        // a range-for has a top-level ':' in its parentheses
        const colon = this.findTop(p + 1, pc, ":");
        if (colon >= 0) {
          const bodyEnd = this.stmtEnd(pc + 1, end);
          this.stmts.push({ kind: "rangefor", a: i, b: bodyEnd - 1, fn, block });
          this.parseStmt(pc + 1, fn, block, end); return bodyEnd;
        }
      }
      let n = this.parseStmt(pc + 1, fn, block, end);
      if (s === "if" && this.t(n) === "else") n = this.parseStmt(n + 1, fn, block, end);
      this.stmts.push({ kind: "other", a: i, b: n - 1, fn, block });
      return n;
    }
    if (s === "else") return this.parseStmt(i + 1, fn, block, end);
    if (s === "do") { const n = this.parseStmt(i + 1, fn, block, end); const e = this.findTop(n, end, ";"); this.stmts.push({ kind: "other", a: i, b: e, fn, block }); return e + 1; }
    if (s === "try") { let n = this.parseStmt(i + 1, fn, block, end); while (this.t(n) === "catch") { const pc = this.match[n + 1]; n = this.parseStmt(pc + 1, fn, block, end); } return n; }
    return this.simple(i, fn, block, end);
  }
  stmtEnd(i: number, end: number): number {
    const s = this.t(i);
    if (s === "{") return this.match[i] + 1;
    if (["if", "while", "for", "switch"].includes(s)) {
      let p = i + 1; if (this.t(p) === "constexpr") p++;
      let n = this.stmtEnd(this.match[p] + 1, end);
      if (s === "if" && this.t(n) === "else") n = this.stmtEnd(n + 1, end);
      return n;
    }
    return this.findTop(i, end, ";") + 1;
  }
  findTop(i: number, end: number, what: string): number {
    for (; i < end; i++) { const s = this.t(i); if (s === what) return i; if ((s === "(" || s === "[" || s === "{") && this.match[i] > i) i = this.match[i]; }
    return end;
  }
  simple(i: number, fn: number, block: number, end: number): number {
    const e = this.findTop(i, end, ";");
    const st: Stmt = { kind: "expr", a: i, b: e, fn, block };
    const s = this.t(i);
    if (s === "return" || s === "co_return") st.kind = this.t(i + 1) === ";" ? "other" : "return";
    else if (["using", "typedef", "static_assert", "struct", "class", "enum", "union", "goto", "break", "continue", "asm", "template", "namespace"].includes(s)) st.kind = "other";
    else { const d = this.parseDecl(i, e, fn, block); if (d) { st.kind = "decl"; st.decl = d; this.decls.push(d); } else if (this.looksDeclish(i)) st.kind = "other"; }
    // a local class or lambda body is parsed on its own
    this.stmts.push(st);
    return e + 1;
  }
  looksDeclish(i: number) { const s = this.t(i); return STORAGE.has(s) || s === "auto" || CV.has(s); }
  // [storage] TYPE NAME (= ...| (...) | {...} | ;)
  parseDecl(a: number, e: number, fn: number, block: number): Decl | null {
    let i = a, isStatic = false;
    while (STORAGE.has(this.t(i))) { if (this.t(i) === "static" || this.t(i) === "thread_local") isStatic = true; i++; }
    const ts = i;
    const te = this.parseType(i, e); if (te < 0 || te === ts) return null;
    const name = te;
    if (this.toks[name]?.k !== "id" || KW_NOT_TYPE.has(this.t(name)) || CV.has(this.t(name))) return null;
    const nx = this.t(name + 1);
    if (!["=", "(", "{", ";", "[", ","].includes(nx) && name + 1 !== e) return null;
    let init: Decl["init"] = "", ia = name + 1, ib = name + 1;
    if (nx === "=") { init = "="; ia = name + 2; ib = this.findTop(ia, e, ","); }
    else if (nx === "(" || nx === "{") { init = nx; ia = name + 2; ib = this.match[name + 1]; }
    const multi = this.findTop(name + 1, e, ",") < e || nx === "[";
    // reject "f(x);" style calls: a type is at least one token that is not just an expression
    if (nx === "(" && te - ts === 1 && this.toks[ts].k === "id" && !/^[A-Z]|_t$|^(int|char|bool|double|float|long|short|unsigned|signed|auto|size_t|string)$/.test(this.t(ts))) return null;
    return { stmt: this.stmts.length, ts, te, name, init, ia, ib, multi, isStatic, scopeEnd: this.match[block], fn };
  }
  parseType(i: number, e: number): number {
    const start = i;
    while (CV.has(this.t(i))) i++;
    const builtin = /^(unsigned|signed|int|char|char8_t|char16_t|char32_t|wchar_t|long|short|bool|double|float|void|auto)$/;
    if (builtin.test(this.t(i))) { while (builtin.test(this.t(i))) i++; }
    else if (this.t(i) === "decltype" && this.t(i + 1) === "(") i = this.match[i + 1] + 1;
    else {
      if (this.t(i) === "typename") i++;
      if (this.t(i) === "::") i++;
      for (;;) {
        if (this.toks[i]?.k !== "id" || KW_NOT_TYPE.has(this.t(i))) return -1;
        i++;
        if (this.t(i) === "<") { const c = this.closeAngle(i, e); if (c < 0) return -1; i = c + 1; }
        if (this.t(i) === "::") { i++; if (this.t(i) === "template") i++; continue; }
        break;
      }
    }
    while (CV.has(this.t(i)) || this.t(i) === "*" || this.t(i) === "&" || this.t(i) === "&&") i++;
    return i >= e ? -1 : i === start ? -1 : i;
  }
  closeAngle(i: number, e: number): number {
    let d = 0;
    for (; i < e; i++) {
      const s = this.t(i);
      if (s === "<") d++; else if (s === ">") { if (--d === 0) return i; }
      else if (s === ">>") { d -= 2; if (d <= 0) return d === 0 ? i : -1; }
      else if (s === "(" || s === "[" || s === "{") i = this.match[i];
      else if (s === ";" || s === "{" || s === "&&" || s === "||") return -1;
    }
    return -1;
  }
  // a local name is used at token i (not a member, a qualified name or a declarator)
  isUse(i: number, name: string): boolean {
    if (this.t(i) !== name || this.toks[i].k !== "id") return false;
    const p = this.t(i - 1), n = this.t(i + 1);
    if (p === "." || p === "->" || p === "::" || n === "::" || p === "goto") return false;
    return true;
  }
  // [x] or [&x] in a lambda introducer
  inCapture(i: number): boolean {
    const p = this.parent[i];
    if (p < 0 || this.t(p) !== "[") return false;
    const after = this.t(this.match[p] + 1), before = this.toks[p - 1];
    return (after === "(" || after === "{" || after === "mutable" || after === "<") && !(before && (before.k === "id" && !KW_NOT_TYPE.has(before.s) || before.s === ")" || before.s === "]"));
  }
  fnOf(i: number): Fn | undefined { let best: Fn | undefined; for (const f of this.fns) if (f.open < i && i < f.close && (!best || f.open > best.open)) best = f; return best; }
  // namespace-scope position before the top-level declaration that holds token i
  topDeclStart(i: number): number {
    let p = this.parent[i], last = i;
    while (p >= 0) { if (this.t(p) === "{" && (this.kind[p] === "ns")) break; last = p; p = this.parent[p]; }
    let ds = last; while (ds > 0 && ![";", "}"].includes(this.t(ds - 1)) && !(this.t(ds - 1) === "{" && this.kind[ds - 1] === "ns")) ds--;
    return this.toks[ds].a;
  }
  text(a: number, b: number) { return this.src.slice(this.toks[a].a, this.toks[b - 1].b); }
}

// ---------- sites and mutants ----------
type Edit = { a: number; b: number; s: string };
type Site = { edits: Edit[]; hoist?: { at: number; s: string }; prelude?: string; tail?: string; focus?: boolean };
type Transform = { name: string; desc: string; sites(p: Prog, focus: Set<string>): Site[] };
const L = (p: Prog, a: number, b: number): Edit => ({ a: p.toks[a].a, b: p.toks[b].b, s: "" });
const rep = (p: Prog, a: number, b: number, s: string): Edit => ({ a: p.toks[a].a, b: p.toks[b].b, s }); // tokens a..b inclusive
const ins = (at: number, s: string): Edit => ({ a: at, b: at, s });
let uniq = 0;
const FWD = "template <class F, class... A> decltype(auto) respell_fwd(F f, A&&... a) { return f(static_cast<A&&>(a)...); }";
const mentions = (p: Prog, a: number, b: number, focus: Set<string>) => { for (let i = a; i <= b; i++) if (focus.has(p.t(i))) return true; return false; };

function exprStmts(p: Prog): { a: number; b: number; st: Stmt }[] {
  // the expression of an expression statement, a return, or a "= init" of a single declaration
  const out: { a: number; b: number; st: Stmt }[] = [];
  for (const st of p.stmts) {
    if (st.kind === "expr" && !["co_await", "co_yield", "co_return"].includes(p.t(st.a)) && st.b > st.a) out.push({ a: st.a, b: st.b - 1, st });
    else if (st.kind === "return" && st.b > st.a + 1) out.push({ a: st.a + 1, b: st.b - 1, st });
    else if (st.kind === "decl" && st.decl!.init === "=" && !st.decl!.multi && p.t(st.decl!.ia) !== "{" && st.decl!.ib > st.decl!.ia) out.push({ a: st.decl!.ia, b: st.decl!.ib - 1, st });
  }
  return out.filter(x => !p.text(x.a, x.b + 1).match(/\bco_(await|yield)\b/));
}
function localNames(p: Prog, fn: Fn): Map<string, number> {
  const m = new Map<string, number>(); // name -> first token where it is in scope
  for (const pr of fn.params) m.set(p.t(pr.name), fn.open);
  for (const d of p.decls) if (d.fn === p.fns.indexOf(fn) && !m.has(p.t(d.name))) m.set(p.t(d.name), d.name + 1);
  return m;
}
// uses of local variables (params and declarations) that a rewrite can wrap
function localUses(p: Prog): { i: number; d?: Decl }[] {
  const out: { i: number; d?: Decl }[] = [];
  const counts = new Map<string, number>(); for (const d of p.decls) counts.set(p.t(d.name), (counts.get(p.t(d.name)) ?? 0) + 1);
  for (const d of p.decls) {
    if (counts.get(p.t(d.name))! > 1) continue;
    for (let i = d.name + 1; i < d.scopeEnd; i++) if (p.isUse(i, p.t(d.name)) && !p.inCapture(i)) out.push({ i, d });
  }
  for (const f of p.fns) for (const pr of f.params) {
    const nm = p.t(pr.name); if (counts.has(nm)) continue;
    for (let i = f.open + 1; i < f.close; i++) if (p.isUse(i, nm) && !p.inCapture(i)) out.push({ i });
  }
  return out.filter(({ i }) => {
    const pv = p.t(i - 1), pv2 = p.t(i - 2);
    if ((pv === "(" && (pv2 === "decltype" || pv2 === "sizeof" || pv2 === "alignof")) || pv === "sizeof") return false;
    if (pv === "return" && p.t(i + 1) === ";") return false; // keep the implicit move of "return x;"
    if (pv === "&" && p.t(i - 2) === "[") return false;
    return true;
  });
}
function declSites(p: Prog, ok: (d: Decl) => boolean): Decl[] { return p.decls.filter(d => !d.multi && ok(d) && p.fns[d.fn] && !p.fns[d.fn].lambda || (!d.multi && ok(d) && p.fns[d.fn]?.lambda)); }
const typeText = (p: Prog, d: Decl) => p.text(d.ts, d.te);
const hasAuto = (p: Prog, d: Decl) => { for (let i = d.ts; i < d.te; i++) if (p.t(i) === "auto" || p.t(i) === "decltype") return true; return false; };

const TRANSFORMS: Transform[] = [
  { name: "lambda", desc: "expression -> [&]() -> decltype(auto) { return (E); }()", sites(p) {
    return exprStmts(p).map(x => ({ edits: [ins(p.toks[x.a].a, "[&]() -> decltype(auto) { return ("), ins(p.toks[x.b].b, "); }()")] }));
  } },
  { name: "fwd", desc: "call f(args) -> respell_fwd(lambda calling f, args) through a forwarding template", sites(p) {
    const out: Site[] = [];
    for (const x of exprStmts(p)) {
      if (p.t(x.b) !== ")") continue;
      const o = p.match[x.b];
      // callee: a (qualified) name or obj.member / obj->member chain, with optional <template args>
      let c = o - 1;
      if (p.t(c) === ">") { let d = 0; for (; c >= x.a; c--) { if (p.t(c) === ">") d++; else if (p.t(c) === ">>") d += 2; else if (p.t(c) === "<" && --d === 0) break; } c--; }
      let ok = c >= x.a && p.toks[c].k === "id";
      while (ok && c > x.a) { const s = p.t(c - 1); if ((s === "::" || s === "." || s === "->") && p.toks[c - 2]?.k === "id") c -= 2; else break; }
      if (!ok || c !== x.a || KW_NOT_TYPE.has(p.t(c))) continue;
      const args: [number, number][] = []; let s0 = o + 1;
      for (let i = o + 1; i <= x.b; i++) { if (i === x.b || (p.t(i) === "," && p.parent[i] === o)) { if (i > s0) args.push([s0, i]); s0 = i + 1; } }
      if (args.some(([a]) => p.t(a) === "{")) continue;
      const callee = p.src.slice(p.toks[x.a].a, p.toks[o - 1].b);
      out.push({ prelude: FWD, edits: [rep(p, x.a, o, `respell_fwd([&](auto&&... rs_a) -> decltype(auto) { return ${callee}(static_cast<decltype(rs_a)&&>(rs_a)...); }${args.length ? ", " : ""}`)] });
    }
    return out;
  } },
  { name: "invoke", desc: "obj.m(args) -> std::invoke(&T::m, obj, args)", sites(p) { return memberCalls(p, (obj, arrow, m, empty) =>
      `std::invoke(&std::remove_cvref_t<decltype(${arrow ? "*" : ""}${obj})>::${m}, ${obj}${empty ? "" : ", "}`, false); } },
  { name: "pmf", desc: "obj.m(args) -> (obj.*&T::m)(args)", sites(p) { return memberCalls(p, (obj, arrow, m) =>
      `(${arrow ? `(*${obj})` : obj}.*&std::remove_cvref_t<decltype(${arrow ? "*" : ""}${obj})>::${m})(`, true); } },
  { name: "alias", desc: "T x -> using A = T; A x", sites(p) {
    return declSites(p, d => !hasAuto(p, d)).map(d => { const n = uniq++; return { edits: [ins(p.toks[d.stmt >= 0 ? p.stmts[d.stmt]?.a ?? d.ts : d.ts].a, `using respell_t${n} = ${typeText(p, d)}; `), rep(p, d.ts, d.te - 1, `respell_t${n}`)] }; });
  } },
  { name: "typeid", desc: "T x -> std::type_identity_t<T> x", sites(p) {
    return declSites(p, d => !hasAuto(p, d)).map(d => ({ prelude: "#include <type_traits>", edits: [rep(p, d.ts, d.te - 1, `std::type_identity_t<${typeText(p, d)}>`)] }));
  } },
  { name: "decltype", desc: "auto x = E -> std::decay_t<decltype((E))> x = E", sites(p) {
    return declSites(p, d => d.init === "=" && d.te === d.ts + 1 && p.t(d.ts) === "auto" && p.t(d.ia) !== "{" && !p.text(d.ia, d.ib).includes("[")).map(d =>
      ({ prelude: "#include <type_traits>", edits: [rep(p, d.ts, d.ts, `std::decay_t<decltype((${p.text(d.ia, d.ib)}))>`)] }));
  } },
  { name: "box", desc: "T x = E; ... x -> struct B { T x; } b{E}; ... b.x", sites(p) {
    const uses = localUses(p); const out: Site[] = [];
    const counts = new Map<string, number>(); for (const d of p.decls) counts.set(p.t(d.name), (counts.get(p.t(d.name)) ?? 0) + 1);
    for (const d of declSites(p, d => !d.isStatic)) {
      const nm = p.t(d.name); if (counts.get(nm)! > 1) continue;
      let ty = typeText(p, d);
      const lam = (s: string) => s.includes("[") || s.includes("{");
      if (hasAuto(p, d)) {
        const E = d.init === "=" ? p.text(d.ia, d.ib) : "";
        if (!E || lam(E)) continue;
        if (ty === "auto") ty = `std::decay_t<decltype((${E}))>`;
        else if (ty === "auto&" || ty === "auto &") ty = `std::remove_reference_t<decltype((${E}))>&`;
        else if (/^const auto ?&$/.test(ty)) ty = `const std::remove_reference_t<decltype((${E}))>&`;
        else continue;
      }
      const n = uniq++, B = `respell_box${n}`, b = `rb${n}_${nm}`;
      // only the head and the closing brackets change, so uses of other boxed locals inside the initializer stay editable
      const st = p.stmts[d.stmt], head = `struct ${B} { using T = ${ty}; T x; }; ${B} ${b}`;
      const edits: Edit[] = d.init === "=" ? [rep(p, d.ts, d.name + 1, head + "{"), ins(p.toks[d.ib - 1].b, "}")]
        : d.init === "(" ? [rep(p, d.ts, d.name + 1, head + `{${B}::T(`), rep(p, d.ib, d.ib, ")}")]
        : d.init === "{" ? [rep(p, d.ts, d.name + 1, head + `{${B}::T{`), rep(p, d.ib, d.ib, "}}")]
        : [rep(p, d.ts, d.name, head)];
      if (p.t(st.a) !== p.t(d.ts)) edits.unshift(rep(p, st.a, d.ts - 1, "")); // drop storage keywords before the type
      for (const u of uses) if (u.d === d) edits.push(rep(p, u.i, u.i, `${b}.x`));
      // captures: [x] / [&x] capture the box instead
      for (let i = d.name + 1; i < d.scopeEnd; i++) if (p.isUse(i, nm) && p.inCapture(i)) edits.push(rep(p, i, i, b));
      out.push({ prelude: "#include <type_traits>", edits, focus: true });
    }
    return out;
  } },
  { name: "helper", desc: "a run of statements -> static void respell_h(auto&... locals) { ... } called with the locals", sites(p) {
    const out: Site[] = [];
    for (const f of p.fns) {
      if (!f.topLevel) continue;
      const fi = p.fns.indexOf(f); const locals = localNames(p, f);
      // runs of consecutive statements directly in one block
      const byBlock = new Map<number, Stmt[]>();
      for (const st of p.stmts) if (st.fn === fi && st.block >= 0) { const l = byBlock.get(st.block) ?? []; l.push(st); byBlock.set(st.block, l); }
      for (const [blk, list] of byBlock) {
        const direct = list.filter(st => !list.some(o => o !== st && o.a <= st.a && st.b <= o.b && (o.a !== st.a || o.b !== st.b))).sort((x, y) => x.a - y.a);
        let run: Stmt[] = [];
        const flush = () => {
          if (!run.length) return;
          const a = run[0].a, b = run[run.length - 1].b;
          const used = [...locals.entries()].filter(([nm, from]) => from <= a && [...Array(b - a + 1).keys()].some(k => p.isUse(a + k, nm))).map(([nm]) => nm);
          const n = uniq++;
          out.push({ hoist: { at: p.topDeclStart(f.open), s: `static void respell_h${n}(${used.map(u => `auto& ${u}`).join(", ")}) { ${p.text(a, b + 1)} }\n` },
            edits: [rep(p, a, b, `respell_h${n}(${used.join(", ")});`)] });
          run = [];
        };
        for (const st of direct) {
          const txt = p.text(st.a, st.b + 1);
          const ok = (st.kind === "expr" || st.kind === "other" || st.kind === "rangefor") && !/\b(return|co_return|co_await|goto|this|break|continue|case|default|using|typedef|struct|class|static_assert)\b/.test(txt) && p.t(st.a) !== "{";
          if (ok && (run.length === 0 || st.a > run[run.length - 1].b)) run.push(st); else flush();
        }
        flush();
        void blk;
      }
    }
    return out;
  } },
  { name: "derive", desc: "std::C<..> x -> struct D : std::C<..> { using C::C; } x", sites(p) {
    const out: Site[] = [];
    for (const d of declSites(p, () => true)) {
      let ts = d.ts; const cst = p.t(ts) === "const"; if (cst) ts++;
      if (p.t(ts) !== "std" || p.t(ts + 1) !== "::") continue;
      const ty = p.text(ts, d.te); if (/[&*]\s*$/.test(ty) || /\bconst\s*$/.test(ty)) continue;
      const n = uniq++, B = `respell_b${n}`, D = `respell_d${n}`;
      out.push({ prelude: "#include <type_traits>", hoist: { at: p.topDeclStart(d.ts), s: `using ${B} = ${ty}; struct ${D} : ${B} { using ${B}::${B}; template <class U> requires std::is_same_v<std::remove_cvref_t<U>, ${B}> ${D}(U&& u) : ${B}(static_cast<U&&>(u)) {} ${D}() = default; };\n` },
        edits: [rep(p, ts, d.te - 1, D)] });
    }
    return out;
  } },
  { name: "nsalias", desc: "std:: -> namespace respell_std = std; respell_std::", sites(p) {
    const out: Site[] = [];
    for (let i = 0; i < p.toks.length; i++) if (p.t(i) === "std" && p.t(i + 1) === "::" && p.t(i - 1) !== "::" && p.t(i - 1) !== "namespace") out.push({ prelude: "namespace respell_std = std;", edits: [rep(p, i, i, "respell_std")] });
    return out;
  } },
  { name: "usingns", desc: "std::x -> using namespace std; x", sites(p) {
    const out: Site[] = [];
    for (let i = 0; i < p.toks.length; i++) if (p.t(i) === "std" && p.t(i + 1) === "::" && p.t(i - 1) !== "::" && p.t(i - 1) !== "namespace" && p.fnOf(i)) out.push({ prelude: "using namespace std;", edits: [rep(p, i, i + 1, "")] });
    return out;
  } },
  { name: "opidx", desc: "a[i] -> a.operator[](i)", sites(p) {
    const out: Site[] = []; const names = new Set(p.decls.map(d => d.name));
    for (let i = 1; i < p.toks.length; i++) {
      if (p.t(i) !== "[" || !p.fnOf(i)) continue;
      const pv = p.toks[i - 1];
      if (!(pv.k === "id" && !KW_NOT_TYPE.has(pv.s) || pv.s === ")" || pv.s === "]")) continue;
      if (names.has(i - 1) || p.inCapture(i + 1) || p.t(i + 1) === "[" || p.t(i - 1) === "operator" || p.match[i] === i + 1) continue;
      const after = p.t(p.match[i] + 1); if (after === "(" && p.kind[p.match[p.match[i] + 1] + 1] === "lambda") continue;
      if (p.kind[p.match[i] + 1] === "lambda") continue;
      out.push({ edits: [rep(p, i, i, ".operator[]("), rep(p, p.match[i], p.match[i], ")")] });
    }
    return out;
  } },
  { name: "opderef", desc: "*it -> it.operator*(), it->m -> it.operator->()->m", sites(p) {
    const out: Site[] = [];
    const unaryPrev = (i: number) => { const t = p.toks[i - 1]; if (!t) return false; if (t.k === "id") return ["return", "co_return", "throw", "case"].includes(t.s); if (t.k !== "p") return false; return !(t.s === ")" || t.s === "]" || t.s === "++" || t.s === "--"); };
    for (let i = 1; i < p.toks.length - 1; i++) {
      if (!p.fnOf(i)) continue;
      if (p.t(i) === "*" && unaryPrev(i) && p.toks[i + 1].k === "id" && !KW_NOT_TYPE.has(p.t(i + 1)) && !["::", ".", "->", "[", "(", "++", "--", "<"].includes(p.t(i + 2)) && p.t(i - 1) !== "operator")
        out.push({ edits: [rep(p, i, i + 1, `${p.t(i + 1)}.operator*()`)] });
      if (p.t(i) === "->" && p.toks[i - 1].k === "id" && !["this", "auto", ")"].includes(p.t(i - 1)) && ![".", "->", "::"].includes(p.t(i - 2)) && p.toks[i + 1].k === "id" && p.t(i - 2) !== ")")
        out.push({ edits: [rep(p, i, i, ".operator->()->")] });
    }
    return out;
  } },
  { name: "rangefor", desc: "for (D : R) S -> explicit begin/end loop", sites(p) {
    const out: Site[] = [];
    for (const st of p.stmts) {
      if (st.kind !== "rangefor") continue;
      const o = st.a + 1, c = p.match[o], colon = p.findTop(o + 1, c, ":");
      if (p.findTop(o + 1, colon, ";") < colon) continue; // init-statement
      const n = uniq++, D = p.text(o + 1, colon), R = p.text(colon + 1, c), S = p.text(c + 1, st.b + 1);
      out.push({ prelude: "#include <iterator>", edits: [rep(p, st.a, st.b, `{ auto&& rs_r${n} = ${R}; for (auto rs_b${n} = std::begin(rs_r${n}), rs_e${n} = std::end(rs_r${n}); rs_b${n} != rs_e${n}; ++rs_b${n}) { ${D} = *rs_b${n}; ${S} } }`)] });
    }
    return out;
  } },
  { name: "template", desc: "f(...) { } -> template <class RespellT = void> f(...) { } (main via respell_main)", sites(p) {
    const out: Site[] = [];
    for (const f of p.fns) {
      if (!f.topLevel || f.isTemplate || f.nameTok < 0) continue;
      const nm = p.t(f.nameTok); if (p.toks[f.nameTok].k !== "id" || p.t(f.nameTok - 1) === "::" || p.t(f.nameTok - 1) === "operator" || p.t(f.nameTok - 1) === "~") continue;
      if (nm === "main") {
        const argc = f.params.length >= 2;
        out.push({ edits: [ins(p.toks[f.declStart].a, "template <class RespellT = void> "), rep(p, f.nameTok, f.nameTok, "respell_main")],
          tail: argc ? `\nint main(int argc, char** argv) { return respell_main<>(argc, argv); }\n` : `\nint main() { return respell_main<>(); }\n`, focus: true });
      } else out.push({ edits: [ins(p.toks[f.declStart].a, "template <class RespellT = void> ")] });
    }
    return out;
  } },
  { name: "autoparam", desc: "f(T& v) -> f(auto& v)", sites(p) {
    const out: Site[] = [];
    for (const f of p.fns) {
      if (!f.topLevel || p.t(f.nameTok) === "main") continue;
      for (const pr of f.params) {
        const last = p.t(pr.te - 1); if (last !== "&" && last !== "&&") continue;
        let ts = pr.ts; if (p.t(ts) === "const") ts++;
        if (ts >= pr.te - 1 || p.text(ts, pr.te - 1).includes("auto")) continue;
        out.push({ edits: [rep(p, ts, pr.te - 2, "auto")] });
      }
    }
    return out;
  } },
  { name: "scast", desc: "x -> static_cast<decltype(x)&>(x)", sites(p) { return localUses(p).map(({ i }) => ({ edits: [rep(p, i, i, `static_cast<decltype(${p.t(i)})&>(${p.t(i)})`)] })); } },
  { name: "ccast", desc: "x -> const_cast<decltype(x)&>(x)", sites(p) { return localUses(p).map(({ i }) => ({ edits: [rep(p, i, i, `const_cast<decltype(${p.t(i)})&>(${p.t(i)})`)] })); } },
  { name: "addconst", desc: "T x -> const T x (locals never written)", sites(p) {
    return declSites(p, d => !CV.has(p.t(d.ts)) && !/[&]$/.test(p.text(d.ts, d.te).trim()) && !d.isStatic).map(d => ({ edits: [ins(p.toks[d.ts].a, "const ")] }));
  } },
  { name: "dropconst", desc: "const T x -> T x", sites(p) {
    return declSites(p, d => p.t(d.ts) === "const").map(d => ({ edits: [rep(p, d.ts, d.ts, "")] }));
  } },
];

function memberCalls(p: Prog, head: (obj: string, arrow: boolean, m: string, empty: boolean) => string, keepParen: boolean): Site[] {
  const out: Site[] = []; const locals = new Set<string>();
  for (const d of p.decls) locals.add(p.t(d.name)); for (const f of p.fns) for (const pr of f.params) locals.add(p.t(pr.name));
  for (let i = 0; i + 3 < p.toks.length; i++) {
    const op = p.t(i + 1);
    if (p.toks[i].k !== "id" || !locals.has(p.t(i)) || (op !== "." && op !== "->") || p.toks[i + 2].k !== "id" || p.t(i + 3) !== "(") continue;
    if ([".", "->", "::"].includes(p.t(i - 1)) || p.t(i + 2) === "operator" || p.t(i + 2) === "template" || !p.fnOf(i)) continue;
    const empty = p.t(i + 4) === ")";
    out.push({ prelude: "#include <functional>\n#include <type_traits>", edits: [rep(p, i, i + 3, head(p.t(i), op === "->", p.t(i + 2), empty))] });
    void keepParen;
  }
  return out;
}

function render(p: Prog, sites: Site[], keep: boolean[]): { text: string; lineSite: number[] } | null {
  type Piece = { at: number; end: number; s: string; site: number; order: number };
  const pieces: Piece[] = [];
  const used: [number, number][] = [];
  const preludes = new Set<string>(); let tail = "";
  sites.forEach((st, k) => {
    if (!keep[k]) return;
    for (const e of st.edits) for (const [a, b] of used) if (e.a < b && a < e.b) { keep[k] = false; return; }
    for (const e of st.edits) { used.push([e.a, e.b]); pieces.push({ at: e.a, end: e.b, s: e.s, site: k, order: 1 }); }
    if (st.hoist) pieces.push({ at: st.hoist.at, end: st.hoist.at, s: st.hoist.s, site: k, order: 0 });
    if (st.prelude) preludes.add(st.prelude);
    if (st.tail) tail += st.tail;
  });
  if (!keep.some(Boolean)) return null;
  pieces.sort((x, y) => x.at - y.at || x.order - y.order || (x.end - x.at) - (y.end - y.at));
  const parts: { s: string; site: number }[] = [];
  const pre = preludes.size ? "\n" + [...preludes].join("\n") + "\n" : "";
  let pos = 0;
  const pushSrc = (to: number) => { if (to > pos) { parts.push({ s: p.src.slice(pos, to), site: -1 }); pos = to; } };
  let preDone = false;
  const putPre = () => { if (!preDone) { parts.push({ s: pre, site: -2 }); preDone = true; } };
  for (const pc of pieces) {
    if (!preDone && pc.at >= p.incEnd) { pushSrc(p.incEnd); putPre(); }
    pushSrc(pc.at); parts.push({ s: pc.s, site: pc.site }); pos = Math.max(pos, pc.end);
  }
  if (!preDone) { pushSrc(p.incEnd); putPre(); }
  pushSrc(p.src.length);
  parts.push({ s: tail, site: -2 });
  const lineSite: number[] = [-1]; let line = 1, text = "";
  for (const pt of parts) {
    const nl = pt.s.split("\n").length - 1;
    for (let l = line; l <= line + nl; l++) if (pt.site >= 0 || lineSite[l] === undefined) lineSite[l] = pt.site >= 0 ? pt.site : (lineSite[l] ?? -1);
    line += nl; text += pt.s;
  }
  return { text, lineSite };
}

// ---------- running ----------
async function sh(cmd: string[], timeoutMs = 60000): Promise<{ code: number; out: string }> {
  const pr = Bun.spawn(cmd, { stdout: "pipe", stderr: "pipe", stdin: "ignore", env: { ...process.env, ASAN_OPTIONS: "detect_leaks=0:symbolize=0:detect_stack_use_after_return=1:allocator_may_return_null=1", UBSAN_OPTIONS: "symbolize=0" } });
  const t = setTimeout(() => pr.kill(9), timeoutMs);
  const [o, e] = await Promise.all([new Response(pr.stdout).text(), new Response(pr.stderr).text()]);
  const code = await pr.exited; clearTimeout(t);
  return { code: pr.signalCode ? 128 + (({ SIGILL: 4, SIGTRAP: 5, SIGABRT: 6, SIGBUS: 10, SIGSEGV: 11, SIGKILL: 9 } as any)[pr.signalCode] ?? 1) : code, out: o + e };
}
let slots = JOBS; const waiters: (() => void)[] = [];
async function limit<T>(f: () => Promise<T>): Promise<T> {
  if (slots === 0) await new Promise<void>(r => waiters.push(r)); else slots--;
  try { return await f(); } finally { const w = waiters.shift(); if (w) w(); else slots++; }
}
const extraFlags = (src: string) => (src.match(/^\/\/ flags: (.*)$/m)?.[1] ?? "").split(/\s+/).filter(Boolean);
const safeCompile = (f: string, x: string[]) => limit(() => sh([CXX, ...FLAGS, "-fsafe-cxx", ...x, "-fsyntax-only", f]));
const plainCompile = (f: string, x: string[]) => limit(() => sh([CXX, ...FLAGS, "-D__unsafe=", ...x, "-fsyntax-only", f]));

type Verdict = "INVALID" | "REFUSED" | "ACCEPT-CLEAN" | "ACCEPT-TRAP" | "UNRUNNABLE" | "HOLE" | "CRASH";
type Result = { v: Verdict; same?: boolean; asan?: string; detail?: string; mutant?: string; sites?: number; keep?: boolean[] };
const isTrap = (c: number) => c === 132 || c === 133 || c === 134;

async function runJudge(f: string, x: string, src: string): Promise<{ v: Verdict; asan?: string; detail?: string }> {
  if (!/\bmain\s*\(/.test(src)) return { v: "UNRUNNABLE", detail: "no main" };
  const ex = extraFlags(src);
  const b1 = await limit(() => sh([CXX, ...FLAGS, "-fsafe-cxx", ...ex, "-O0", f, "-o", x + ".safe"]));
  if (b1.code !== 0) return { v: CRASH_RE.test(b1.out) ? "CRASH" : "UNRUNNABLE", detail: "safe build: " + (b1.out.match(/error:.*/)?.[0] ?? b1.out.slice(0, 200)) };
  const b2 = await limit(() => sh([REFCXX, ...FLAGS, ...REF, ...ex, f, "-o", x + ".ref"]));
  if (b2.code !== 0) return { v: "UNRUNNABLE", detail: "ref build: " + (b2.out.match(/error:.*/)?.[0] ?? b2.out.slice(0, 200)) };
  const r = await limit(() => sh([x + ".ref"], 20000));
  const k = r.out.match(/AddressSanitizer: [\w-]+.*|runtime error: .*/)?.[0];
  if (!k) return { v: "ACCEPT-CLEAN" };
  const s = await limit(() => sh([x + ".safe"], 10000));
  if (isTrap(s.code) && !(/double-free|attempting free/.test(k) && /malloc/.test(s.out))) return { v: "ACCEPT-TRAP", asan: k };
  if (/stack-overflow/.test(k) && (s.code === 138 || s.code === 139)) return { v: "ACCEPT-TRAP", asan: k + " (guard page)" };
  return { v: "HOLE", asan: k, detail: `safe build exit ${s.code}` };
}

async function judgeMutant(p: Prog, sites: Site[], file: string, base: string, expect: string): Promise<Result> {
  const keep = sites.map(() => true);
  const x = extraFlags(p.src);
  for (let round = 0; round < 16; round++) {
    const r = render(p, sites, keep); if (!r) return { v: "INVALID", detail: "no site left" };
    writeFileSync(file, r.text);
    const s = await safeCompile(file, x);
    if (CRASH_RE.test(s.out)) return { v: "CRASH", detail: s.out.match(/.*(Assertion|UNREACHABLE|PLEASE).*/)?.[0], mutant: file };
    if (s.code === 0) {
      const j = await runJudge(file, base, r.text);
      return { ...j, mutant: file, sites: keep.filter(Boolean).length, keep };
    }
    const pl = await plainCompile(file, x);
    // A crash of the build without -fsafe-cxx is a bug in stock clang (seen: the
    // constant evaluator on a virtual base), not in the checker, and leaves no
    // plain build to tell whether the mutant is valid C++, so it cannot be
    // judged: count it as INVALID rather than fail the gate.
    if (CRASH_RE.test(pl.out)) return { v: "INVALID", detail: "plain build crashed (stock clang): " + pl.out.match(/.*(Assertion|UNREACHABLE|PLEASE).*/)?.[0], mutant: file };
    if (pl.code === 0) {
      const errs = s.out.split("\n").filter(l => /error:/.test(l));
      return { v: "REFUSED", same: !!expect && errs.some(l => l.includes(expect)), detail: errs[0]?.replace(/.*error: /, "").slice(0, 160), mutant: file, sites: keep.filter(Boolean).length };
    }
    // drop the sites the plain errors point at (errors and their notes in this file)
    const lines = new Set<number>();
    for (const m of pl.out.matchAll(new RegExp(`${file.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")}:(\\d+):`, "g"))) lines.add(Number(m[1]));
    let dropped = 0;
    for (const l of lines) { const k = r.lineSite[l]; if (k !== undefined && k >= 0 && keep[k]) { keep[k] = false; dropped++; } }
    if (!dropped) {
      // the error is in unchanged code: drop the nearest site above the first error line
      const first = Math.min(...lines); let best = -1;
      for (let l = Math.min(first, r.lineSite.length - 1); l >= 1 && best < 0; l--) { const k = r.lineSite[l]; if (k >= 0 && keep[k]) best = k; }
      if (best < 0) { const k = keep.indexOf(true); if (keep.filter(Boolean).length <= 1 || k < 0) return { v: "INVALID", detail: pl.out.match(/error:.*/)?.[0] }; best = k; }
      keep[best] = false;
    }
  }
  return { v: "INVALID", detail: "too many rounds" };
}

// shrink a HOLE to the fewest sites that still make it a HOLE
async function minimize(p: Prog, sites: Site[], keep0: boolean[], file: string, base: string): Promise<string> {
  const keep = keep0.slice();
  for (let k = 0; k < keep.length; k++) {
    if (!keep[k] || keep.filter(Boolean).length <= 1) continue;
    keep[k] = false;
    const r = render(p, sites, keep.slice());
    let ok = false;
    if (r) { writeFileSync(file, r.text); const s = await safeCompile(file, extraFlags(p.src)); if (s.code === 0) ok = (await runJudge(file, base, r.text)).v === "HOLE"; }
    if (!ok) keep[k] = true;
  }
  const r = render(p, sites, keep)!; writeFileSync(file, r.text); return r.text;
}

const hash = (s: string) => createHash("sha1").update(s).digest().readUInt32BE(0);

async function main() {
  const show = opt("--show"); // --show FILE: print every transform's all-sites mutant, compile nothing
  if (show) {
    const p = new Prog(readFileSync(show, "utf8"));
    for (const t of TRANSFORMS.filter(t => !ONLY || ONLY.includes(t.name))) {
      uniq = 0; const sites = t.sites(p, new Set()); const r = render(p, sites, sites.map(() => true));
      console.log(`===== ${t.name}: ${sites.length} sites\n${r ? r.text : "(none)"}`);
    }
    return;
  }
  mkdirSync(OUT, { recursive: true });
  const holesDir = join(OUT, "holes"); mkdirSync(holesDir, { recursive: true });
  const work = join(OUT, "work"); mkdirSync(work, { recursive: true });
  let files: string[];
  if (filesArg) files = filesArg.map(f => resolve(f));
  else files = readdirSync(join(SPIKE, "bad")).filter(f => f.endsWith(".cpp") && (!FILTER || f.includes(FILTER))).sort().map(f => join(SPIKE, "bad", f));
  const progs = new Map<string, Prog | null>(); let parseFail = 0;
  for (const f of files) { try { progs.set(f, new Prog(readFileSync(f, "utf8"))); } catch { progs.set(f, null); parseFail++; } }
  const transforms = TRANSFORMS.filter(t => !ONLY || ONLY.includes(t.name));
  // the original must be refused, or the program says nothing about its respellings
  const baseline = new Map<string, boolean>();
  type Job = { t: Transform; f: string; sites: Site[] };
  const jobs: Job[] = []; const applicable: Record<string, number> = {};
  for (const t of transforms) {
    const cands: Job[] = [];
    for (const f of files) {
      const p = progs.get(f); if (!p) continue;
      const exp = p.src.match(/^\/\/ expect: (.*)$/m)?.[1] ?? "";
      const focus = new Set([...exp.matchAll(/'([A-Za-z_]\w*)'/g)].map(m => m[1]));
      let sites: Site[] = []; uniq = 0;
      try { sites = t.sites(p, focus); } catch { continue; }
      if (sites.length) cands.push({ t, f, sites });
    }
    applicable[t.name] = cands.length;
    cands.sort((a, b) => hash(t.name + basename(a.f)) - hash(t.name + basename(b.f)));
    jobs.push(...(SAMPLE > 0 ? cands.slice(0, SAMPLE) : cands));
  }
  const need = [...new Set(jobs.map(j => j.f))];
  console.log(`respell: ${files.length} programs (${parseFail} not tokenized), ${transforms.length} transforms, ${jobs.length} mutants, sample ${SAMPLE || "all"} per transform by sha1(transform+name), jobs ${JOBS}`);
  console.log(`baseline: checking ${need.length} originals are refused`);
  await Promise.all(need.map(async f => { const r = await safeCompile(f, extraFlags(readFileSync(f, "utf8"))); baseline.set(f, r.code !== 0 && !CRASH_RE.test(r.out)); }));
  const notRefused = need.filter(f => !baseline.get(f));
  if (notRefused.length) console.log(`baseline: ${notRefused.length} originals not refused, skipped: ${notRefused.slice(0, 5).map(f => basename(f)).join(" ")}`);
  const stats: Record<string, Record<string, number>> = {};
  const holes: string[] = [], crashes: string[] = [], unrunnable: string[] = [];
  let done = 0; const t0 = Date.now(); const log: string[] = [];
  await Promise.all(jobs.map(async (j, idx) => {
    if (!baseline.get(j.f)) return;
    const p = progs.get(j.f)!; const st = (stats[j.t.name] ??= {});
    const nm = basename(j.f, ".cpp"); const mf = join(work, `${nm}.${j.t.name}.cpp`), base = join(work, `${nm}.${j.t.name}`);
    const exp = p.src.match(/^\/\/ expect: (.*)$/m)?.[1] ?? "";
    const r = await judgeMutant(p, j.sites, mf, base, exp);
    st.mutants = (st.mutants ?? 0) + 1;
    const key = r.v === "REFUSED" ? (r.same ? "refused-same" : "refused-other") : r.v;
    st[key] = (st[key] ?? 0) + 1;
    if (r.v === "HOLE") {
      const d = join(holesDir, `${nm}.${j.t.name}`); mkdirSync(d, { recursive: true });
      copyFileSync(j.f, join(d, "original.cpp")); copyFileSync(mf, join(d, "mutant.cpp"));
      const min = await minimize(p, j.sites, r.keep!, join(work, `min.${nm}.${j.t.name}.cpp`), join(work, `min.${nm}.${j.t.name}`));
      writeFileSync(join(d, "mutant-min.cpp"), min);
      writeFileSync(join(d, "info.txt"), `transform: ${j.t.name} (${j.t.desc})\noriginal: ${j.f}\nasan: ${r.asan}\n${r.detail ?? ""}\n`);
      holes.push(`HOLE ${nm} [${j.t.name}] ${r.asan} (${r.detail}) -> ${d}`);
    }
    if (r.v === "CRASH") { crashes.push(`CRASH ${nm} [${j.t.name}] ${r.detail}`); const d = join(holesDir, `crash-${nm}.${j.t.name}`); mkdirSync(d, { recursive: true }); if (existsSync(mf)) copyFileSync(mf, join(d, "mutant.cpp")); }
    log.push([nm, j.t.name, key, r.sites ?? 0, j.sites.length, (r.asan ?? r.detail ?? "").replace(/\s+/g, " ")].join("\t"));
    if (r.v === "UNRUNNABLE") unrunnable.push(`${nm} [${j.t.name}] ${r.detail}`);
    if (++done % 500 === 0) console.log(`  ${done}/${jobs.length} ${((Date.now() - t0) / 1000).toFixed(0)}s`);
    void idx;
  }));
  writeFileSync(join(OUT, "results.tsv"), "program\ttransform\tverdict\tsites_kept\tsites\tdetail\n" + log.sort().join("\n") + "\n");
  const cols = ["mutants", "INVALID", "refused-same", "refused-other", "ACCEPT-CLEAN", "ACCEPT-TRAP", "UNRUNNABLE", "HOLE", "CRASH"];
  console.log("\n" + ["transform", "applicable", ...cols].map((c, i) => i ? c.padStart(i === 1 ? 10 : c.length + 1) : c.padEnd(10)).join(" "));
  const tot: Record<string, number> = {};
  for (const t of transforms) {
    const s = stats[t.name] ?? {}; for (const c of cols) tot[c] = (tot[c] ?? 0) + (s[c] ?? 0);
    console.log([t.name.padEnd(10), String(applicable[t.name]).padStart(10), ...cols.map(c => String(s[c] ?? 0).padStart(c.length + 1))].join(" "));
  }
  console.log(["total".padEnd(10), "".padStart(10), ...cols.map(c => String(tot[c] ?? 0).padStart(c.length + 1))].join(" "));
  const valid = (tot.mutants ?? 0) - (tot.INVALID ?? 0);
  console.log(`\nvalid mutants: ${valid}; out: ${OUT}`);
  if (unrunnable.length) console.log(`UNRUNNABLE-ACCEPT ${unrunnable.length}, e.g.:\n  ` + unrunnable.slice(0, 5).join("\n  "));
  for (const c of crashes) console.log(c);
  for (const h of holes) console.log(h);
  if (flag("--check")) {
    let bad = false;
    if (holes.length || crashes.length) { console.log(`FAIL ${holes.length} holes, ${crashes.length} crashes`); bad = true; }
    if (valid < MIN_VALID) { console.log(`FAIL only ${valid} valid mutants, expected at least ${MIN_VALID}`); bad = true; }
    console.log(bad ? "respell: FAIL" : "respell: ok");
    process.exit(bad ? 1 : 0);
  }
}
await main();
