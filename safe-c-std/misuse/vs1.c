/* A payload that holds a pointer: its bytes read back would forge one. */
#include "vstream.h"
struct p { const char *_Static _Nullable q; };
int main(void){ struct p a={"hi"}; struct vstream s={0}; vstream_add(&s,1,&a,sizeof a); vstream_free(&s); return 0; }
