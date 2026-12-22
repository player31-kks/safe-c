// The address of a wide local where a plain pointer is stored is an error inside
// __unsafe too: the message was dropped there and the invalid call crashed code
// generation.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -include safec.h -verify %s
unsigned long parse_val(const char *p, char *_Unchecked *endp); // expected-note 2 {{passing argument}}
__unsafe unsigned long in_function(const char *p) {
  char *endp; // expected-note {{declared here}} expected-note {{declare it as 'char *__single endp;'}}
  return parse_val(p, &endp); // expected-error {{incompatible nested pointer type}}
}
unsigned long in_block(const char *p) {
  char *endp; // expected-note {{declared here}} expected-note {{declare it as 'char *__single endp;'}}
  __unsafe { return parse_val(p, &endp); } // expected-error {{incompatible nested pointer type}}
}
