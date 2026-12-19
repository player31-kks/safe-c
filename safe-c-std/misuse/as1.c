/* A copy used after the arena was reset. */
#include "arena.h"
int main(void){ struct arena *_Owned _Nullable a=arena_new(64); if(!a) return 1; char b[4]="abc"; struct arena_str *_Nullable s=arena_str(a,b,3); arena_reset(a); int r=s&&s->len?s->b[0]:0; arena_free(a); return r; }
