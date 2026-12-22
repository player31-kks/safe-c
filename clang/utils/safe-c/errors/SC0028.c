struct s { _Atomic int n; };
void f(struct s *a, struct s *b) { *a = *b; }
