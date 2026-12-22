// What a file asks the linker for about the symbols other files define, and how
// to vouch for one that is not defined in Safe C.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -S -emit-llvm %t/uses.c -o - | FileCheck --check-prefix=USES --implicit-check-not=safe_c.vouched %s
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -fno-safe-c-link-check -ffreestanding -nostdinc -S -emit-llvm %t/uses.c -o - | FileCheck --check-prefix=OFF --implicit-check-not="external constant i8" %s
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -fno-safe-c-link-check -fsafe-c-link-check -ffreestanding -nostdinc -S -emit-llvm %t/uses.c -o - | FileCheck --check-prefix=USES %s
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -S -emit-llvm %t/defines.c -o %t/d.ll
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -S -emit-llvm %t/declares.c -o %t/u.ll
// RUN: grep weak %t/d.ll | grep -o 'type_differs[^ ]*' | sort > %t/provided
// RUN: grep 'external constant' %t/u.ll | grep -o 'type_differs[^ ]*' | sort > %t/asked
// RUN: comm -23 %t/asked %t/provided | count 0
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -S -emit-llvm %t/wrong.c -o %t/w.ll
// RUN: grep 'external constant' %t/w.ll | grep -o 'type_differs[^ ]*' | sort > %t/wrong
// RUN: comm -23 %t/wrong %t/provided | FileCheck --check-prefix=WRONG %s
// RUN: FileCheck --check-prefix=ASKED --implicit-check-not=failed %s < %t/asked

//--- uses.c
extern int ordinary(int x);
__unsafe extern int vouched(int x);
extern const int vouched_limit;
__unsafe extern const int vouched_limit;
struct opaque;
extern int with_struct(struct opaque *p);
int f(struct opaque *p) { return ordinary(1) + vouched(2) + vouched_limit + with_struct(p); }
// USES-DAG: @__safec_type_differs_or_defined_without_safe_c.ordinary.{{[0-9A-F]+}} = external constant i8
// USES-DAG: @__safec_type_differs_or_defined_without_safe_c.f.{{[0-9A-F]+}} = weak
// OFF: @__safec_type_differs_or_defined_without_safe_c.f.{{[0-9A-F]+}} = weak

// A definition answers a file that sees its struct or its size and one that
// doesn't, and a compile-time assert that is never called needs no definition.
//--- defines.c
struct s { int x; };
const struct s g = { 1 };
extern const int sized[];
const int sized[2] = {1, 2};

//--- declares.c
struct s;
extern const struct s g;
extern const int sized[];
__attribute__((error("assert"))) extern void failed(void);
int take(const struct s *p);
int is_g(const struct s *p) { return p == &g; }
const void *_Unchecked address(void) { return &sized; }
void check(void) { if (0) failed(); }
// ASKED: type_differs_or_defined_without_safe_c.g.
// ASKED: type_differs_or_defined_without_safe_c.sized.

// A size that comes in a later declaration counts: this one was not compared,
// so it linked and read past the end.
//--- wrong.c
extern const int sized[];
extern const int sized[9];
int last(void) { return sized[8]; }
// WRONG: type_differs_or_defined_without_safe_c.sized.
