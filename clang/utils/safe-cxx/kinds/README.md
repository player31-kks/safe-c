# Kind closure

Every Clang statement and expression kind the Safe C++ checker can see is classified once in
[`SafeCXXKinds.def`](../../../include/clang/Sema/SafeCXXKinds.def): followed by the borrow checker
(Modeled, Merge), unable to carry a borrow (Irrelevant), or refused (Refused, RefusedOwn, RefusedIfBorrow
when it could hold a borrow, NotCxx). A kind Clang adds later turns the build red until someone decides
which it is, so a new C++ feature cannot pass through the checker unclassified.

Two things enforce it:

- **The build.** `kindStatus` in `SemaSafeCXX.cpp` is a switch over `Stmt::StmtClass` built from the table,
  with no default and `-Wswitch` as an error. A missing kind, a misspelled or abstract one and a doubled
  row all fail to compile. `BanVisitor::VisitStmt` calls it on every node it walks, so a Refused kind is
  refused wherever checked code can hold it (`safe-cxx-census-positions.cpp` covers the places).
- **`check.ts`** (the `kinds` gate in `check-all.sh`, under a second). It reads `StmtNodes.td` and the table
  and fails on:
  - a concrete kind with no row, a row for a kind that does not exist, or a kind with two rows;
  - an empty table, or fewer than 200 kinds read (a parser that stopped matching);
  - a Refused kind with no `safe-cxx-census*.cpp` test showing its message `('Kind')`, unless it occurs only
    in uninstantiated templates or is listed in `UNREACHABLE` in the script with the reason no program
    can reach it;
  - a function a row cites as `Class::method` (the code that follows or refuses the kind) that no longer
    exists in `SemaSafeCXX.cpp` or `clang/lib/Analysis/LifetimeSafety`.

```sh
bun clang/utils/safe-cxx/kinds/check.ts
bash clang/utils/safe-c/check-all.sh kinds
```

## The fallback

`FactsGenerator` is a `ConstStmtVisitor`: a kind with no `Visit` method gives its value no loans, so an
unfollowed kind would borrow nothing. That is fail-open on its own. The table is what closes it: a kind
the borrow checker does not follow is either Irrelevant (its row says why it cannot carry a borrow:
a number, a constant, null) or refused by `BanVisitor`. RefusedIfBorrow kinds are accepted only as a
prvalue whose type cannot hold a borrow.

## Holes found

Writing a program for each Refused kind found one the walk missed: a designator that overrides part of an
earlier initializer (`{.p = f(), .p.a = 1}`) makes a `DesignatedInitUpdateExpr` that exists only in the
list's semantic form, which `BanVisitor` does not walk. It was accepted; it is now refused from
`VisitInitListExpr`. It was not a memory error: an aggregate that holds a borrow is refused by the
view-class rule before this matters.
