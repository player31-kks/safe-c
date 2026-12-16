namespace lib {
template <class T> struct Bag {
  T &get(unsigned i);
  template <class U> void grow(U n);
  void push(const T &x);
  void sort();
  void sort(int (*less)(const T &, const T &));
};
}
