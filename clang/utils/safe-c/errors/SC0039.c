struct __attribute__((packed)) s { char c; int n; };
int *f(struct s *s) { return &s->n; }
