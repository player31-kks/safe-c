// A library struct laid out like struct tm: ints, then a long and a pointer.
struct zbox { int a, b, c, d, e, f, g, h, i; long off; const char *zone; };
