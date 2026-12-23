// The std streams count as owning (safecxx-std.apinotes) only because checked
// code cannot point one at a stream buffer or stream it chose: each way to do
// so is refused here.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: not %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 %s 2>&1 | FileCheck %s
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -DOWNED_ONLY %s

#include <fstream>
#include <iostream>
#include <sstream>

#ifndef OWNED_ONLY
void rebind(std::ostream &os, std::stringstream &ss) {
  os.rdbuf(ss.rdbuf());
  os.tie(&ss);
}

struct Derived : std::iostream {
  Derived(std::streambuf *b) : std::iostream(b) {
    set_rdbuf(b);
    init(b);
  }
  void take(Derived &o) {
    move(o);
    swap(o);
  }
};

void build(std::stringbuf &sb) {
  std::istream in(&sb);
  std::ostream out(&sb);
  std::iostream both(&sb);
}

#endif

// A stream that owns its buffer is fine, and so is passing one by reference.
void write(std::ostream &os) { os << 1; }
int owned() {
  std::ostringstream os;
  write(os);
  return os.str().size() == 1 ? 0 : 1;
}

// CHECK-DAG: error: 'std::basic_ios::rdbuf' is not allowed in Safe C++
// CHECK-DAG: error: 'std::basic_ios::tie' is not allowed in Safe C++
// CHECK-DAG: error: 'std::basic_ios::set_rdbuf' is not allowed in Safe C++
// CHECK-DAG: error: 'std::basic_ios::init' is not allowed in Safe C++
// CHECK-DAG: error: 'std::basic_ios::move' is not allowed in Safe C++
// CHECK-DAG: error: 'std::basic_iostream::swap' is not allowed in Safe C++
// CHECK-DAG: stream-binding.cpp:19:{{.*}}error: a stream built on a stream buffer is not allowed in Safe C++
// CHECK-DAG: stream-binding.cpp:30:{{.*}}error: a stream built on a stream buffer is not allowed in Safe C++
// CHECK-DAG: stream-binding.cpp:31:{{.*}}error: a stream built on a stream buffer is not allowed in Safe C++
// CHECK-DAG: stream-binding.cpp:32:{{.*}}error: a stream built on a stream buffer is not allowed in Safe C++
