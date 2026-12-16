// RUN: rm -rf %t && mkdir -p %t
// RUN: %clang_cc1 -fmodules -fimplicit-module-maps -fmodules-cache-path=%t/ModulesCache -fdisable-module-hash -fapinotes-modules -I %S/Inputs/Headers %s -x c++ -ast-dump -ast-dump-filter Bag | FileCheck %s

#include "SafeCXXEffect.h"

// The notes are on the class template's members; the members of a
// specialization, and of a member template's specialization, carry them too.
void use(lib::Bag<int> &b) {
  b.get(0);
  b.grow(1L);
  b.push(1);
  b.sort();
}

// CHECK-LABEL: ClassTemplateDecl {{.*}} Bag
// CHECK:       CXXMethodDecl {{.*}} get 'T &(unsigned int)'
// CHECK-NEXT:    ParmVarDecl
// CHECK-NEXT:    SafeCXXEffectAttr {{.*}} Implicit Reads
// CHECK:       CXXMethodDecl {{.*}} grow 'void (U)'
// CHECK-NEXT:    ParmVarDecl
// CHECK-NEXT:    SafeCXXEffectAttr {{.*}} Implicit Invalidates
// CHECK:       CXXMethodDecl {{.*}} push 'void (const T &)'
// CHECK-NEXT:    ParmVarDecl
// CHECK-NEXT:    SafeCXXEffectAttr {{.*}} Implicit KeepsElements
// CHECK:       CXXMethodDecl {{.*}} sort 'void ()'
// CHECK-NEXT:    SafeCXXEffectAttr {{.*}} Implicit KeepsElements
// CHECK:       CXXMethodDecl {{.*}} sort 'void (int (*)(const T &, const T &))'
// CHECK-NOT:     SafeCXXEffectAttr
// CHECK:       ClassTemplateSpecializationDecl {{.*}} Bag
// CHECK:       CXXMethodDecl {{.*}} get 'int &(unsigned int)'
// CHECK:         SafeCXXEffectAttr {{.*}} Reads
// CHECK:       CXXMethodDecl {{.*}} grow 'void (long)'
// CHECK:         SafeCXXEffectAttr {{.*}} Invalidates
