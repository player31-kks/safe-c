<p align="center">
  <img src="safe-c-docs/assets/logo-c.svg" alt="Safe C" width="96">
  <img src="safe-c-docs/assets/logo-cxx.svg" alt="Safe C++" width="96">
</p>

<h1 align="center">Memory safe C and C++, checked at compile time</h1>

<p align="center">A verifiably safe subset of ISO C and C++. Advanced analysis finds memory bugs at compile time, like Rust.</p>

<p align="center">
  <a href="https://safe-c-project.github.io/playground/"><b>Try it in the browser</b></a> ·
  <a href="https://safe-c-project.github.io/docs/install/"><b>Get started</b></a> ·
  <a href="https://safe-c-project.github.io/docs/"><b>Docs</b></a>
</p>

<p align="center"><sub>Currently in alpha · Built on ISO C, ISO C++ and Clang</sub></p>

Safe C and Safe C++ are a static analyzer you run next to the compiler you use today, or a compiler you build with. The goal: if `safecc` or `safec++` compiles it, it is as safe as Rust.

<p align="center">
  <img src="safe-c-docs/assets/error-c.svg" alt="safecc rejects reading score after free(score); clang -Wall -Wextra gives no warning" width="410">
  <img src="safe-c-docs/assets/error-cxx.svg" alt="safec++ rejects using a reference into a vector after push_back; clang++ -Wall -Wextra gives no warning" width="410">
</p>

## What it does to your code

- **It's still C and C++.** You write a checked subset of the language you already use. The parts that can't be checked (`new`, raw pointer math, unchecked casts) are refused, and each error comes with a suggested fix.
- **C++ needs almost no annotations.** Most of a port is ordinary C++ with a few rewrites. C needs ownership annotations like `_Owned` and `__counted_by`.
- **One file at a time.** Checked and unchecked files link together. Code you can't check yet goes in `__unsafe`.
- **About as fast as Rust.** Everything is checked at compile time except bounds, which are checked at run time.
- **Check only, if you want.** `safec++ -fsyntax-only file.cpp` gives you the list of errors and leaves your build alone.

## Install

```sh
brew install safe-c-project/tap/safe-c    # macOS arm64, Linux
```

Or the [installer script](https://safe-c-project.github.io/docs/install/), or a package from [releases](https://github.com/safe-c-project/safe-c/releases) (macOS, Linux, and a check-only Windows package for Safe C++).

For coding agents (Claude Code, Codex, Cursor and others), the [Safe C skills](https://github.com/safe-c-project/safe-c-skill) teach the agent to compile with `safecc` or `safec++` and apply the safe rewrite each error suggests. Before changing any code, the agent asks what you want: an assessment of the work (the default), one file ported as a pilot, the whole project, or only new code checked. In Claude Code: `/plugin marketplace add safe-c-project/safe-c-skill`, then `/plugin install safe-c@safe-c-project`.

## What people say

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
- [Compared to Fil-C, P3390, Carbon and others](https://safe-c-project.github.io/docs/comparison/)
- [FAQ](https://safe-c-project.github.io/docs/faq/)

Found a memory bug it accepts? [Report it](https://github.com/safe-c-project/safe-c/issues/new?template=hole.md).

Apache License v2.0 with LLVM Exceptions, like LLVM.
