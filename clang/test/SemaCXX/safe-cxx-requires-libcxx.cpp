// Safe C++'s bounds checks are libc++'s hardening. With another standard
// library, v[i] would compile unchecked, so a translation unit that includes
// one is refused.

// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-other-stdlib -verify=other %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -DNO_STD -verify=none %s

// Claiming to be libc++ does not let another library through: its own version
// macro still refuses it, and so does a _LIBCPP_VERSION defined outside a
// system header (on the command line or in the file).
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-other-stdlib -D_LIBCPP_VERSION=1 -verify=other %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-other-stdlib -DSPOOF -verify=other %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-unnamed-stdlib -verify=unnamed %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-unnamed-stdlib -DSPOOF -verify=spoof %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-unnamed-stdlib -D_LIBCPP_VERSION=1 -verify=cmdline %s

#ifdef SPOOF
#define _LIBCPP_VERSION 210000 // spoof-error {{a standard library other than libc++ is not allowed}}
#endif

#ifndef NO_STD
#include <vector>
// other-error@Inputs/safe-cxx-other-stdlib/vector:* {{a standard library other than libc++ is not allowed; its bounds checks come from libc++'s hardening}}
// unnamed-error@Inputs/safe-cxx-unnamed-stdlib/vector:* {{a standard library other than libc++ is not allowed}}
// cmdline-error@* {{a standard library other than libc++ is not allowed}}
// unnamed-note@* {{build with -stdlib=libc++}}
// spoof-note@* {{build with -stdlib=libc++}}
// cmdline-note@* {{build with -stdlib=libc++}}
int f(std::vector<int> &v) { return v[0]; } // unchecked with that library
#else
// A file with no standard headers needs no library.
// none-no-diagnostics
int g(int x) { return x + 1; }
#endif
