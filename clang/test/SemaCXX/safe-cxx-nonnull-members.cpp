// A std::unique_ptr or std::shared_ptr member not declared _Nullable is never
// empty while code can reach it (std2::box in P3390): every constructor sets
// it, nothing may empty it, and only code that may run on a moved-from object
// sees it empty. A _Nullable one is checked before each dereference.

// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-smart-ptr -verify %s

#include <memory>

struct T {
  int v = 0;
  void bump() { ++v; }
};

// No constructor sets the member: the compiler's default constructor leaves
// it empty, and get() would read null.
struct NoInit {
  std::unique_ptr<int> p;
  int get() { return *p; }
};
int noInit() {
  NoInit t; // expected-error {{the constructor the compiler writes for 'NoInit', which leaves non-null member 'p' empty is not allowed in Safe C++; give 'p' a default member initializer (= std::make_unique<...>(...)), write a constructor that sets it, or declare it 'std::unique_ptr<int> _Nullable p'}} expected-note {{in implicit default constructor for 'NoInit' first required here}}
  return t.get();
}

// Empty in the middle of a method, refilled before it returns: get() reads it
// while it is null.
struct Middle {
  std::unique_ptr<int> p = std::make_unique<int>(1);
  int get() { return *p; }
  void refill() {
    p.reset(); // expected-error {{resetting non-null member 'p' is not allowed in Safe C++; assign a new value with std::make_unique, or declare it 'std::unique_ptr<int> _Nullable p' and check it before use}}
    int v = get();
    p = std::make_unique<int>(v + 1);
  }
};

// Every constructor must fill it, with a value known to be non-null.
struct Ctors {
  std::unique_ptr<int> p;
  std::shared_ptr<int> s;
  Ctors() : s(std::make_shared<int>(1)) {} // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null is not allowed in Safe C++; initialize it in the member initializer list or with a default member initializer, from std::make_unique(...) or a pointer checked non-null, or declare it 'std::unique_ptr<int> _Nullable p'}}
  explicit Ctors(int) : p(nullptr), s(std::make_shared<int>(1)) {} // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null}}
  // A parameter may be empty, _Nonnull or not.
  explicit Ctors(std::unique_ptr<int> q) : p(std::move(q)), s(std::make_shared<int>(2)) {} // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null}}
  explicit Ctors(std::unique_ptr<int> _Nonnull q, int) : p(std::move(q)), s(std::make_shared<int>(2)) {} // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null}}
  explicit Ctors(char) : p(std::make_unique<int>(1)), s() {} // expected-error {{a constructor that leaves non-null member 's' empty or possibly null is not allowed in Safe C++; initialize it in the member initializer list or with a default member initializer, from std::make_shared(...)}}
  // Set in the body is too late: the member is empty until then.
  explicit Ctors(long) : s(std::make_shared<int>(1)) { p = std::make_unique<int>(2); } // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null}}
};

struct NullDefault {
  std::unique_ptr<int> p = nullptr;
  NullDefault() {} // expected-error {{a constructor that leaves non-null member 'p' empty or possibly null}}
};

struct Agg {
  std::unique_ptr<int> p;
  int n = 0;
};
Agg aggNull() { return Agg{nullptr, 1}; } // expected-error {{initializing non-null member 'p' with a value that may be null is not allowed in Safe C++; initialize it with std::make_unique(...) or a pointer checked non-null, or declare it 'std::unique_ptr<int> _Nullable p'}}
Agg aggEmpty() { return Agg{}; } // expected-error {{initializing non-null member 'p' with a value that may be null}}

// What may empty a non-null member is refused where it happens.
struct Ops {
  std::unique_ptr<T> p = std::make_unique<T>();
  std::shared_ptr<T> s = std::make_shared<T>();
  T *release() { return p.release(); } // expected-error {{releasing non-null member 'p' is not allowed in Safe C++; assign a new value with std::make_unique, or declare it 'std::unique_ptr<T> _Nullable p' and check it before use}}
  void assignNull() { p = nullptr; } // expected-error {{assigning a value that may be null to non-null member 'p' is not allowed in Safe C++; assign std::make_unique(...) or a pointer checked non-null first, or declare it 'std::unique_ptr<T> _Nullable p'}}
  void assignEmpty() { p = {}; } // expected-error {{assigning a value that may be null to non-null member 'p'}}
  void assignParam(std::unique_ptr<T> q) { p = std::move(q); } // expected-error {{assigning a value that may be null to non-null member 'p'}}
  void swapParam(std::unique_ptr<T> q) { p.swap(q); } // expected-error {{swapping non-null member 'p' with a value that may be null is not allowed in Safe C++; swap it with another non-null member or a pointer checked non-null, or declare it _Nullable}}
  void stdSwap(std::unique_ptr<T> _Nullable &r) { std::swap(p, r); } // expected-error {{swapping non-null member 'p' with a value that may be null}}
  std::unique_ptr<T> moveOut() { return std::move(p); } // expected-error {{moving out of non-null member 'p' is not allowed in Safe C++; it would be empty afterwards; use std::exchange(p, std::make_unique(...)) to take it and put a new value in, or declare it _Nullable}}
  std::unique_ptr<T> exchangeNull() { return std::exchange(p, nullptr); } // expected-error {{std::exchange of non-null member 'p' with a value that may be null is not allowed in Safe C++; exchange it with std::make_unique(...) or a pointer checked non-null, or declare it 'std::unique_ptr<T> _Nullable p'}}
  std::unique_ptr<T> &handOut() { return p; } // expected-error {{a non-const reference to non-null member 'p' is not allowed in Safe C++; the code holding it could reset it; pass it as a const reference, or pass *p}}
  void viaRef() {
    auto &r = p; // expected-error {{a non-const reference to non-null member 'p'}}
    r.reset();
  }
  void sharedReset() { s.reset(); } // expected-error {{resetting non-null member 's' is not allowed in Safe C++; assign a new value with std::make_shared, or declare it 'std::shared_ptr<T> _Nullable s' and check it before use}}
  void sharedNull() { s = nullptr; } // expected-error {{assigning a value that may be null to non-null member 's'}}
  void sharedMove() { std::shared_ptr<T> w = std::move(s); } // expected-error {{moving out of non-null member 's'}}
  void otherObject(Ops &o) { o.p.reset(); } // expected-error {{resetting non-null member 'p'}}
  void fromLock(std::weak_ptr<T> w) { s = w.lock(); } // expected-error {{assigning a value that may be null to non-null member 's'}}
};

// weak_ptr::lock() is empty once the object is gone.
int lockLocal(std::weak_ptr<T> w) {
  auto sp = w.lock();
  return sp->v; // expected-error {{dereferencing 'sp', which may be null here is not allowed in Safe C++}}
}
int lockTemp(std::weak_ptr<T> w) {
  return w.lock()->v; // expected-error {{dereferencing the result of weak_ptr::lock() unchecked is not allowed in Safe C++; it is empty once the object is gone; store it (auto sp = w.lock();) and check it (if (sp))}}
}
struct FromLock {
  std::shared_ptr<T> s;
  explicit FromLock(std::weak_ptr<T> w) : s(w.lock()) {} // expected-error {{a constructor that leaves non-null member 's' empty or possibly null}}
};

// A move constructor may move out of its source, which
// the caller gave up; it may not use the source again as a whole.
struct Moves {
  std::unique_ptr<T> p = std::make_unique<T>();
  int n = 0;
  int size() const { return n; }
  Moves() = default;
  Moves(Moves &&o) : p(std::move(o.p)), n(o.size()) {} // expected-error {{using the object after moving out of its non-null member 'p' is not allowed in Safe C++; move members out last, after the last use of the object}}
};
struct ReadAfterMove {
  std::unique_ptr<T> p = std::make_unique<T>();
  ReadAfterMove(ReadAfterMove &&o) : p(std::move(o.p)) { o.p->bump(); } // expected-error {{reading 'p' after moving out of it is not allowed in Safe C++; read it before the move}}
};
struct RvalueMethod {
  std::unique_ptr<T> p = std::make_unique<T>();
  int size() const { return 0; }
  std::unique_ptr<T> take() && {
    auto q = std::move(p);
    size(); // expected-error {{using the object after moving out of its non-null member 'p'}}
    return q;
  }
};

// Moving out of an object that holds one leaves it empty while it is still
// reachable; use after move only covers locals.
struct Holder {
  Moves m;
  void take() { Moves x = std::move(m); } // expected-error {{moving out of an object with a non-null smart pointer member that is not a local variable is not allowed in Safe C++; the member would be empty while the object can still be reached; move only local variables (later uses are then refused), or std::exchange it with a new value}}
};
void moveFromRef(Moves &r) { Moves x = std::move(r); } // expected-error {{moving out of an object with a non-null smart pointer member that is not a local variable}}
int useMovedRvalueRef(Moves &&r) {
  Moves x = std::move(r);
  return r.size(); // expected-error {{'r' is used after it was moved from is not allowed in Safe C++; assign it a new value first}}
}
void removeIf(std::vector<Moves> &v) {
  std::remove_if(v.begin(), v.end(), [](const Moves &) { return true; }); // expected-error {{std::remove_if on elements that hold a non-null smart pointer member is not allowed in Safe C++; it leaves moved-from elements in the range; use std::erase_if, or erase the tail in the same statement}}
}

// A destructor and an assignment operator may run on a moved-from object.
struct InDtor {
  std::unique_ptr<T> p = std::make_unique<T>();
  ~InDtor() { p->bump(); } // expected-error {{dereferencing member 'p' in a destructor, where a move may have left it empty is not allowed in Safe C++; check it first (if (p))}}
};
struct CallInDtor {
  std::unique_ptr<T> p = std::make_unique<T>();
  void touch() { p->bump(); }
  ~CallInDtor() { touch(); } // expected-error {{using the object in a destructor of a class with non-null smart pointer members is not allowed in Safe C++; a move may have left them empty, and what this calls expects them set; work on the members directly here}}
};

// A _Nullable member is checked before each dereference, in the same
// function, with no call in between that may change it.
struct Opt {
  std::unique_ptr<T> _Nullable p;
  std::shared_ptr<const T> _Nullable s;
  void change();
  int unchecked() { return p->v; } // expected-error {{dereferencing _Nullable member 'p' without checking it is not allowed in Safe C++; check it first in this function (if (p)), with no call to a non-const method or user function in between (bind auto &x = *p; once it is checked)}}
  int callBetween() {
    if (p) {
      change();
      return p->v; // expected-error {{dereferencing _Nullable member 'p' without checking it}}
    }
    return 0;
  }
  int sharedStar() { return (*s).v; } // expected-error {{dereferencing _Nullable member 's' without checking it}}
  int viaGet() { return p.get()->v; } // expected-error {{dereferencing _Nullable member 'p' without checking it}}
  int otherObject(Opt &o) {
    if (o.p) {
      change();
      return o.p->v; // expected-error {{dereferencing _Nullable member 'p' without checking it}}
    }
    return 0;
  }
  int afterReset() {
    if (!p)
      return 0;
    p.reset();
    return p->v; // expected-error {{dereferencing _Nullable member 'p' without checking it}}
  }
  int handedOut() {
    if (p)
      return p->v; // expected-error {{dereferencing _Nullable member 'p' without checking it is not allowed in Safe C++; this function also hands it out by non-const reference, so a check cannot be trusted; do not hand it out}}
    auto &r = p;
    (void)r;
    return 0;
  }
};

// A function declared to return _Nonnull has its returns checked.
std::unique_ptr<T> _Nonnull makeT(bool c, std::unique_ptr<T> q) {
  if (c)
    return std::make_unique<T>();
  return q; // expected-error {{returning a value that may be null from a function declared to return _Nonnull is not allowed in Safe C++; return std::make_unique(...) or a pointer checked non-null first}}
}

// The hint names the variable being dereferenced.
int hintName() {
  std::unique_ptr<int> q;
  return *q; // expected-error {{dereferencing 'q', which may be null here is not allowed in Safe C++; check it first (if (q)), or give it a value}}
}
