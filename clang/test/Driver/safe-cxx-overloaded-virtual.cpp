// Safe C++ warns when a function hides a virtual one it looks like it
// overrides; the user's own flags still decide.
// RUN: %clangxx -### -fsafe-cxx -c %s 2>&1 | FileCheck --check-prefix=ON %s
// RUN: %clangxx -### -fsafe-cxx -Wno-overloaded-virtual -c %s 2>&1 | FileCheck --check-prefix=OFF %s
// RUN: %clangxx -### -c %s 2>&1 | FileCheck --check-prefix=PLAIN %s
// RUN: %clangxx -fsafe-cxx -std=c++20 -fsyntax-only %s 2>&1 | FileCheck --check-prefix=WARN %s
// RUN: %clangxx -fsafe-cxx -std=c++20 -fsyntax-only -Wno-overloaded-virtual -Werror %s

// ON: "-Woverloaded-virtual"
// OFF: "-Woverloaded-virtual"{{.*}}"-Wno-overloaded-virtual"
// PLAIN-NOT: "-Woverloaded-virtual"

struct Base {
  virtual int show() const { return 1; }
  virtual ~Base() = default;
};
struct Derived : Base {
  // WARN: warning: 'Derived::show' hides overloaded virtual function
  int show() { return 2; }
};
