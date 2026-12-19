# Safe C++ exemptions: audit of 2026-12-07

An exemption is a place where the `-fsafe-cxx` checker deliberately does not record a borrow, does not end one, takes an
argument as lending nothing, or accepts a construct as safe, to avoid refusing safe code. Blind red-team rounds keep
finding holes in exemptions, so each was measured and judged. Removing an exemption can only refuse more code.

How it was measured: a temporary build with a kill switch at each exemption (not committed), then the spike `good/`
programs, the spike ports and the checked files of the RE2 (`re2-safe/safe-cxx-tools/checked.txt`, 19 files) and
yaml-cpp (22 files) ports compiled with that one exemption off. "Good tests" lists the `good/` programs refused with
it off. "Holes" says whether a later commit had to close a hole in or through it.

Verdicts: KEEP (common real C++ needs it, or a port does), SHRINK (a narrower form stays), REMOVE.

Files: FG = `clang/lib/Analysis/LifetimeSafety/FactsGenerator.cpp`, LA = `LifetimeAnnotations.cpp`, SS =
`clang/lib/Sema/SemaSafeCXX.cpp`. Lines are as of the audit branch.

## Measured (22)

| # | Location | What it exempts | Why (commit) | Good tests refused without it | Ports refused | Holes | Verdict |
|---|---|---|---|---|---|---|---|
| 1 | FG `handleInvalidatingCall`, `InPlace` (was ~2449) | `ranges::transform(X, X.begin(), op)` keeps borrows into `X` | in-place unary transform (a90ef52e) | `inplace-transform` (ranges lines only) | none | yes: 4d3a2d53 (a by-value callable lending into the elements) | **REMOVE**. The iterator form `transform(X.begin(), X.end(), X.begin(), op)` still compiles (its overlap marker at FG 1045 is a different check) |
| 2 | FG `ctorMayKeepScalar` (was ~2694), used in the library-build path | a scalar handed to `emplace`/`make_unique` doesn't lend anything when every constructor of the element takes it by value | round 6 follow-up (88a199e5) | `trusted-r6-scalar-build` | none | yes: round 20 (#131, 15 tests) found conversions through it | **REMOVE**. Only `__unsafe` element classes that may borrow a scalar are affected; build the object first |
| 3 | FG `buildsElementFromConstRef` (was ~2303) | `v.emplace_back(s)` into a view-class element whose constructors take `s` by `const&` does not end `s`'s borrows | trusted classes (#92) | none | none | no | **REMOVE**: nothing measured depends on it |
| 4 | FG `handleInvalidatingCall`, `Keeps` swap list (2363) | `vector`/`deque`/`unique_ptr`/`shared_ptr`/`basic_string::swap` keeps the borrows of `__unsafe` elements | trusted classes (#92) | none | none | no | **REMOVE**: nothing measured depends on it |
| 5 | LA `isSafeCXXViewMethodAssign`, FG `handleAssignmentCall`, SS `SafeCXXCheckRecord` | a view class may define `operator=` from a borrow-free value, taken as a method call, not a rebinding | appending output iterators (#84) | `vassign-output-iterator` | none | no, but 12 `bad/vassign-*` tests probe its edges | **REMOVE**: writing your own appending output iterator is rare; `std::back_inserter` covers it. (FG keeps a non-exempting guard so the refused operator does not crash the analysis) |
| 6 | FG `handleFunctionCall`, `WholeObject` (3323) | a library view built from a plain object by reference refers to the whole object: non-const calls on the object leave it valid | a lock may not outlive its mutex (#117) | `g74-cv-loop` | none | yes: round 19 (#127) found a range class going through it | **SHRINK** to `lock_guard`/`scoped_lock`/`unique_lock`/`shared_lock` built from a standard mutex |
| 7 | FG `RangeForAccessorCalls` (233), LA `isSafeCXXRangeForAccessor` | a range-for's own `begin()`/`end()` do not invalidate the range when both are system-header, `__unsafe`, or return a member's | d642e723 | `g86-range-for-unsafe-accessors`, `g87-range-for-member-accessors` | none | no | KEEP: range-for over your own container class that forwards to a member |
| 8 | FG `handleInvalidatingCall`, std free functions (2394) | `std::begin`/`end`/`size`/`empty`/`as_const` (and r/c variants) do not invalidate their argument | allowlist (bc173ed8), as_const (#93) | `g81-member-range-find-literal-std-begin`, `trusted-r5-as-const-read-algo` | none | no | KEEP: these are `v.begin()` etc., which are element accessors already; generic code calls the free forms |
| 9 | FG `handleInvalidatingCall`, `Reads` (2423) | an algorithm's input iterators do not invalidate borrows of what they point into (unless the algorithm writes its inputs) | trusted classes / algorithm roles (0dbbce56) | `algo-callback-any-of-const`, `algo-callback-find-if-byval`, `trusted-cb-any-of-const`, `trusted-cb-find-if-byval` | none | yes: round 11 and #99 narrowed `algorithmWritesInputs` | KEEP: `std::find`/`any_of` over a container while a range-for or a reference into it is live is everyday C++ |
| 10 | FG `isSafeCXXReadOnlyFormatArg` (809) | `std::format`/`print`/`println` arguments taken by forwarding reference are read-only | 031ad2ee | `println` | none | no | KEEP: printing a value while a view of it is live |
| 11 | FG `buildsStdViewElement` (2262) | `v.emplace_back(s)`, `optional<string_view>(s)`, `o.emplace(s)` do not end `s`'s borrows | c47ca6e7 | none (no test covered it: `good/view-element-build-from-string` added) | none | no | KEEP: without it `vector<string_view>::emplace_back(s)` is refused |
| 12 | FG `byValueParamMayLend` (3440) | a by-value class argument doesn't lend anything unless its members can hand out a borrow | trusted classes (#92) | 9: `trusted-builder`, `trusted-il-variable`, `trusted-inheritance`, `trusted-owner-fields`, `trusted-r6-byval-*` (4), `trusted-refcount` | none | no | KEEP: passing objects and lambdas by value |
| 13 | SS `isStringConstant` (227) | a `static const char* const` / `constexpr` pointer from a literal is a C string | 8412bada, 5fa2790d | `strconst-const-pointer`, `strconst-named-literals` | yaml-cpp: 12 files | no | KEEP: yaml-cpp needs it |
| 14 | SS `isStringLiteralArray` (289) | a `const char a[] = "..."` is a C string | #98 | `cstrarr-local-string-array` | none | no | KEEP: common, and the array's terminator is known at compile time |
| 15 | SS `isSourceLocationName` (308) | `source_location::file_name()`/`function_name()` are C strings | #98 | `srcloc-file-name` | none | no | KEEP: points at static strings the compiler makes; used by logging |
| 16 | SS `isStaticConstTableVar` (689) | a static const table may point at other static const tables | #97 | `g43-constexpr-view`, `stable-ptr-table`, `stable-string-view-table` | RE2: 5 files, yaml-cpp: 7 files | no | KEEP: both ports need it |
| 17 | SS `onlyReads` (825) | a forwarding reference deduced as an iterator lvalue, and `argv`/`getenv` results, are allowed when only read | #85, 954b9af4 | `fwdref-read-only`, `io-args-span`, `io-getenv`, `io-wc` | none | no | KEEP: command-line and environment programs |
| 18 | SS `forwardsOneMemberRange` (439) | a class whose `begin()`/`end()` return one member's may be passed to a library function | re2 asks (#102) | `r19-range-class-span-ok`, `re2ask04-own-range-to-sort` | none (RE2 no longer needs it) | no | KEEP: a wrapper forwarding to a member vector, passed to `std::ranges::sort` |
| 19 | SS `isStdUtilityThatIgnoresRanges` (382) | `std::move` and friends may take a range class of our own | #93 | `owner-basic-use` | RE2: `parse.cc`, `regexp.cc` | no | KEEP: RE2 needs it |
| 20 | SS `isFreshMakeShared` (1451) | a `const shared_ptr` view is allowed when it comes from a fresh `make_shared` | race round t2 (0eb1d216) | `g76-sole-shared-owner`, port `json11` | json11 | no | KEEP: json11 needs it |
| 21 | SS `swapPlacesMayAlias` (5336) | a `swap` of our own is refused only when the library could call it with one object twice | cefe2e68 | `swap-other-type` | yaml-cpp: 4 files | no | KEEP: yaml-cpp needs it |
| 22 | SS `callsArgumentSynchronously` (146) | a named by-reference lambda may be handed to a standard algorithm or a wait predicate | fbcd61b8, a0fbea4c | 11 (`g08-lambda-sort`, `g33-accumulate-lambda`, `g61-count-if-capture`, `g79-named-lambda-algorithm`, ...) | none | no | KEEP: named lambdas passed to algorithms |

## Not measured, kept by reasoning

| Location | What it exempts | Verdict |
|---|---|---|
| LA `isSafeCXXElementAccessor` | non-const `operator[]`, `at`, `front`, `data`, `begin` do not invalidate the container | KEEP: every container use; holes in rounds 1 and 9 were fixed in the interior-loan model, not by dropping it |
| FG `ParamExempt` (`flow`, `spreadToParamOrigins`) | bookkeeping for lifetime-parameter origins, not an exemption | n/a |
| FG `handleAssignmentCall`, view containers and `__unsafe` classes | their `operator=` is handled as a call | KEEP: the call path is the conservative one |
| FG upstream "skip member field expressions" heuristic (`handleInvalidatingCall` tail) | non-Safe-C++ path only; the Safe C++ branch returns before it | n/a |
| SS allowlist entries (std types, functions, `is_constant_evaluated`, `locale::classic`, `cin` reads, static table indexing with a bounds trap) | constructs accepted because they cannot break a rule | KEEP: each is a named library entry, not an analysis shortcut |

## Counts

22 measured: 5 REMOVE, 1 SHRINK, 16 KEEP (5 of them because a port needs it: #13, #16, #19, #20, #21). Of the 4
with past holes, 3 were removed or shrunk (#1, #2, #6); #9 stays (everyday algorithm calls).
