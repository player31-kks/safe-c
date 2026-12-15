// A lambda written in an __unsafe body may go into a std::function there: the
// body is not checked (adb's fdevent_run_on_looper callers). The same lambda
// in a checked body, or stored by a checked template, is still refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/functional
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class> class function;
template <class R, class... A> class function<R(A...)> {
public:
  template <class F> function(F f);
  R operator()(A... a) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <functional>

void post(std::function<void()> f);

__unsafe void run_unsafe(int &n) {
  post([&n]() { n = 1; });
}

void run_checked(int &n) {
  post([&n]() { n = 1; }); // expected-error {{a lambda that borrows and may outlive the call}} expected-error 2 {{a std::function holding a reference, view, iterator or a lambda that borrows is not allowed in Safe C++}} expected-error {{a std::function target that can change its own state when called through const}}
}

template <class F> void store(F f) {
  post(f); // expected-error {{a std::function holding a reference, view, iterator or a lambda that borrows is not allowed in Safe C++}}
}

__unsafe void pass_on(int &n) {
  store([&n]() { n = 1; }); // expected-note {{in instantiation of}}
}
