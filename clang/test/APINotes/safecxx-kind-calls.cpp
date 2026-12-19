// A class API notes mark SafeCXXKind: view is vouched for like one marked
// [[gsl::Pointer]] in its header: checked code may call its methods when the
// header comes in with -isystem (issue #138).
// RUN: rm -rf %t && mkdir -p %t
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -verify -fmodules -fimplicit-module-maps -fmodules-cache-path=%t/ModulesCache -fdisable-module-hash -fapinotes-modules -isystem %S/Inputs/Headers %s
// expected-no-diagnostics

#include "SafeCXXKind.h"

unsigned size(const lib::View &v) { return v.size(); }
