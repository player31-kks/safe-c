/* Changing a copy's length to read past it. */
#include "arena.h"
int main(void){ struct arena *_Owned _Nullable a=arena_new(64); if(!a) return 1; char b[4]="abc"; struct arena_str *_Nullable s=arena_str(a,b,3); int r=0; if(s){ s->len=100; r=s->b[99]; } arena_free(a); return r; }
