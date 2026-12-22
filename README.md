<p align="center">
  <img src="safe-c-docs/assets/logo-c.svg" alt="Safe C" width="96">
  <img src="safe-c-docs/assets/logo-cxx.svg" alt="Safe C++" width="96">
</p>

<h1 align="center">Memory safe C and C++, checked at compile time</h1>

<p align="center">A verifiably safe subset of ISO C and C++. Advanced analysis finds memory bugs at compile time, like Rust.</p>

<p align="center">
  <a href="https://safe-c-project.github.io/playground/"><b>Try it in the browser</b></a> ·
  <a href="https://safe-c-project.github.io/docs/install/"><b>Get started</b></a> ·
  <a href="https://safe-c-project.github.io/docs/"><b>Docs</b></a> ·
  <a href="https://discord.gg/4ncnTQExnV"><b>Discord</b></a>
</p>

<p align="center"><sub>Currently in alpha · Built on ISO C, ISO C++ and Clang</sub></p>

Safe C and Safe C++ are a static analyzer you run next to the compiler you use today, or a compiler you build with. The goal: if `safecc` or `safec++` compiles it, it is as safe as Rust.

<p align="center">
  <img src="safe-c-docs/assets/error-c.svg" alt="safecc rejects reading score after free(score); clang -Wall -Wextra doesn't warn" width="410">
  <img src="safe-c-docs/assets/error-cxx.svg" alt="safec++ rejects using a reference into a vector after push_back; clang++ -Wall -Wextra doesn't warn" width="410">
</p>

## How it works

- **A verifiably safe subset of ISO C and C++.** Footguns like `new` / `delete`, pointer math and dangling references are refused, and each error guides you to a safe replacement, usually a small rewrite into plain C or C++.
- **A borrow checker.** Lifetimes are inferred, as in Rust. Where inference isn't enough, you write them out with compiler annotations (`[[clang::lifetimebound]]` and `[[clang::lifetime_params]]` in C++; in C, ownership macros like `_Owned` plus bounds annotations like `__counted_by`).
- **Adopt it with no risk.** `safecc` / `safec++ -fsyntax-only` runs next to your existing compiler (gcc, clang, MSVC) and gives you a list of errors. It doesn't generate any files, so your build stays as it is.
- **Or use it as your compiler.** It then adds run-time bounds checks where indexing can't be proven safe at compile time: 0% to 9% overhead in our ports. In C, hot functions can prove their bounds instead (`__bounds_proven`) or opt out with `__unsafe`.
- **One file at a time.** Checked and unchecked files link together. Code you can't check yet goes in `__unsafe`.

## Install

```sh
brew install safe-c-project/tap/safe-c    # macOS arm64, Linux
```

Or the [installer script](https://safe-c-project.github.io/docs/install/), or a package from [releases](https://github.com/safe-c-project/safe-c/releases) (macOS, Linux, and a check-only Windows package for Safe C++).

**Coding agents** (Claude Code, Codex, Cursor): the [Safe C skills](https://github.com/safe-c-project/safe-c-skill) have the agent ask what you want first (an assessment, a one-file pilot, the whole project, or new code only), then compile and apply the fix each error suggests. In Claude Code: `/plugin marketplace add safe-c-project/safe-c-skill`, then `/plugin install safe-c@safe-c-project`.

## Quotes and testimonials

*"It's awesome. Yep, it gives you Rust-like safety guarantees using regular C code and annotations, so the code can still compile with any C compiler. The overhead is minimal."* [Frank Denis](https://x.com/jedisct1/status/2134967974297542921), author of libsodium

*"safecc uncovered 3 bugs after few hours annotating my code."* [Zabrane](https://github.com/safe-c-project/safe-c/issues/69#issuecomment-7457656270)

*"I think this is very very promising and I found some problems in our code!"* [Martin Webrant](https://github.com/safe-c-project/safe-c/issues/79#issuecomment-7514944132), running `safec++` on his team's codebase

*"It looks like Safe C++ can be used now."* [Cristian Adam](https://cristianadam.eu/20261217/porting-markus-to-safe-cpp/), after porting his 9,000-line Markdown library with no `__unsafe`

*"Super cool"* Filip Pizło, creator of Fil-C ([post](https://x.com/filpizlo/status/2128330301906796618))

## Learn more

- [Docs](https://safe-c-project.github.io/docs/): the full guide, rules and reference
- [How it works](https://safe-c-project.github.io/docs/how-it-works/): borrow checking, lifetimes, bounds, threads
- [Adopting Safe C++](https://safe-c-project.github.io/docs/adoption-cxx/) and [Adopting Safe C](https://safe-c-project.github.io/docs/adoption/)
- Rules for [Safe C++](https://safe-c-project.github.io/docs/safe-cxx-rules/) and [Safe C](https://safe-c-project.github.io/docs/rules/): what is refused and what to write instead
- [Evidence](https://safe-c-project.github.io/docs/evidence/): CVEs blocked, attack rounds, Lean proofs, real libraries ported
- [Who uses it](https://safe-c-project.github.io/docs/adopters/): projects outside this one
- [Compared to Fil-C, P3390 and others](https://safe-c-project.github.io/docs/comparison/)
- [FAQ](https://safe-c-project.github.io/docs/faq/)
- [Discord](https://discord.gg/4ncnTQExnV): questions, ports in progress, ideas

Found a memory bug it accepts? [Report it](https://github.com/safe-c-project/safe-c/issues/new?template=hole.md).

Apache License v2.0 with LLVM Exceptions, like LLVM.
