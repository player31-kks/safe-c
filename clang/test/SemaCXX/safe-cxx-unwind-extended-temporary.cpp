// An exception that leaves a try block destroys everything the block declared,
// including temporaries extended by its references: a borrow of one is dead in
// the handler, as it is after the block's normal end.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -verify %s

struct [[gsl::Owner]] Str {
  Str();
  Str(int n);
  Str(const Str &) = delete;
  Str &operator=(const Str &) = delete;
  ~Str();
  char at(int i) const;
};

struct [[gsl::Pointer]] View {
  View();
  View(const Str &s [[clang::lifetimebound]]);
  char at(int i) const;
};

void boom();

char ext_const_ref() {
  View v;
  try {
    const Str &t = Str(40); // expected-error {{temporary object does not live long enough}}
    v = t;
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char ext_rvalue_ref() {
  View v;
  try {
    Str &&t = Str(40); // expected-error {{temporary object does not live long enough}}
    v = t;
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char ext_callee_throw() {
  View v;
  try {
    const Str &t = Str(40); // expected-error {{temporary object does not live long enough}}
    v = t;
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

// A temporary extended inside a nested block of the try block.
char ext_nested_block() {
  View v;
  try {
    {
      const Str &t = Str(40); // expected-error {{temporary object does not live long enough}}
      v = t;
      boom();
    }
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char named_local() {
  View v;
  try {
    Str s(40);
    v = s; // expected-error {{local variable 's' does not live long enough}}
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char named_local_callee_throw() {
  View v;
  try {
    Str s(40);
    v = s; // expected-error {{local variable 's' does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

// A borrow taken inside the try block ends at the handler even when what it
// points into is declared outside and outlives the unwind: the rule looks at
// where the borrow is taken, not at the storage (over-strict on purpose).
char outside_local() {
  Str s(40);
  View v;
  try {
    v = s; // expected-error {{local variable 's' does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

// Copying a reference taken before the try takes no new borrow: t's loan
// was issued before the try, so it stays usable in the handler.
char outside_extended_temporary() {
  const Str &t = Str(40);
  View v;
  try {
    v = t;
    boom();
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

// No exception: the extended temporary still ends with its block.
char no_throw_block_end() {
  View v;
  {
    const Str &t = Str(40); // expected-error {{temporary object does not live long enough}}
    v = t;
  } // expected-note {{destroyed here}}
  return v.at(0); // expected-note {{later used here}}
}

// No exception: used inside the try block, while the temporary lives.
char no_throw_inside_try() {
  try {
    const Str &t = Str(40);
    View v = t;
    return v.at(0);
  } catch (...) {
  }
  return 0;
}
