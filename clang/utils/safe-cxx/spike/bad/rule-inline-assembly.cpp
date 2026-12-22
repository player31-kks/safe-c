// expect: inline assembly is not allowed
void fence() { asm volatile("" ::: "memory"); }
