// expect: a 'mutable' field is not allowed
struct cache {
  mutable int hits = 0;
};
