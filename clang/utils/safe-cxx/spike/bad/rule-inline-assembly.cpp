// expect: this inline assembly is not allowed; only assembly that computes an integer from integers is [SCX0069]
// example: SCX0069
// Asm outside a function can define or replace any function, or run at startup.
asm("nop");
