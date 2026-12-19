/* Reading past a copy's length. */
#include "arena.h"
int main(void){ struct arena *_Owned _Nullable a=arena_new(1); if(!a) return 1; char b[4]="abc"; struct arena_str *_Nullable s=arena_str(a,b,3); int r=s?s->b[s->len+3]:0; arena_free(a); return r; }
