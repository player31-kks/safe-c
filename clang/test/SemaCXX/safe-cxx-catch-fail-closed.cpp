// Entering a catch handler ends every borrow taken inside its try block,
// whatever storage it points into: the rule does not list storage kinds, so
// a kind nobody thought of is refused too. A borrow taken before the try, or
// in the handler, stays usable.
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

struct [[gsl::Owner]] Vec {
  Vec();
  Vec(const Vec &) = delete;
  Vec &operator=(const Vec &) = delete;
  ~Vec();
  const Str &operator[](int i) const [[clang::lifetimebound]];
};

struct [[gsl::Owner]] Box {
  Box();
  Box(const Box &) = delete;
  Box &operator=(const Box &) = delete;
  ~Box();
  const Str &operator*() const [[clang::lifetimebound]];
};

void boom();

char named_local() {
  View v;
  try {
    Str s(40);
    v = s; // expected-error {{does not live long enough}}
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char named_local_callee() {
  View v;
  try {
    Str s(40);
    v = s; // expected-error {{does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char const_ref_temp() {
  View v;
  try {
    const Str &t = Str(40); // expected-error {{does not live long enough}}
    v = t;
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char rvalue_ref_temp_callee() {
  View v;
  try {
    Str &&t = Str(40); // expected-error {{does not live long enough}}
    v = t;
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char outer_element() {
  Vec outer;
  View v;
  try {
    v = outer[0]; // expected-error {{does not live long enough}}
    throw 1;
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char outer_element_callee() {
  Vec outer;
  View v;
  try {
    v = outer[0]; // expected-error {{does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char heap_object() {
  Box b;
  View v;
  try {
    v = *b; // expected-error {{does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

struct Holder {
  Str name;
  char member_of_this();
  char member_of_this_callee();
};

// Accepted: *this and its fields belong to the caller, and the unwind into a
// handler of this function cannot end them. These borrows are the
// function-entry loans of *this, the same ones taken before the try.
char Holder::member_of_this() {
  View v;
  try {
    v = name;
    throw 1;
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

char Holder::member_of_this_callee() {
  View v;
  try {
    v = this->name;
    boom();
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

char nested_block() {
  Str s(40);
  View v;
  try {
    {
      v = s; // expected-error {{does not live long enough}}
      boom();
    }
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

// The outer handler ends what the inner try statement borrowed, and so does
// the inner handler.
char inner_try_outer_handler() {
  Str s(40);
  View v;
  try {
    try {
      v = s; // expected-error {{does not live long enough}}
      boom();
    } catch (int) {
    }
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

char inner_try_inner_handler() {
  Str s(40);
  View v;
  try {
    try {
      v = s; // expected-error {{does not live long enough}}
      throw 1;
    } catch (int) { // expected-note {{a borrow taken inside the try block is used in its handler}}
      return v.at(0); // expected-note {{later used here}}
    }
  } catch (...) {
  }
  return 0;
}

// A borrow taken in the inner handler is still taken inside the outer try.
char inner_handler_outer_handler() {
  Str s(40);
  View v;
  try {
    try {
      boom();
    } catch (int) {
      v = s; // expected-error {{does not live long enough}}
      throw;
    }
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
    return v.at(0); // expected-note {{later used here}}
  }
  return 0;
}

// Used after the try statement along the handler path.
char after_try() {
  Str s(40);
  View v;
  try {
    v = s; // expected-error {{does not live long enough}}
    boom();
  } catch (...) { // expected-note {{a borrow taken inside the try block is used in its handler}}
  }
  return v.at(0); // expected-note {{later used here}}
}

// Accepted: taken before the try.
char before_try() {
  Str s(40);
  View v = s;
  try {
    boom();
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

char before_try_element() {
  Vec outer;
  View v = outer[0];
  try {
    boom();
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

char before_try_param(const Str &p) {
  View v = p;
  try {
    boom();
  } catch (...) {
    return v.at(0);
  }
  return 0;
}

// Accepted: taken in the handler itself.
char in_handler() {
  Str s(40);
  View v;
  try {
    boom();
  } catch (...) {
    v = s;
    return v.at(0);
  }
  return 0;
}

// Accepted: taken in the try and used only there.
char inside_try_only() {
  try {
    Str s(40);
    View v = s;
    return v.at(0);
  } catch (...) {
  }
  return 0;
}

// Accepted: re-taken in the handler before the use.
char retaken_in_handler() {
  Str s(40);
  View v;
  try {
    v = s;
    boom();
  } catch (...) {
    v = s;
    return v.at(0);
  }
  return 0;
}

// Accepted: no try at all.
char no_try() {
  Str s(40);
  View v = s;
  boom();
  return v.at(0);
}
