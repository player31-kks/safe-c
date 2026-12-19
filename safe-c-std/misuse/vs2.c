/* Reading bytes into a local that holds a pointer. */
#include "vstream.h"
struct p { int *_Nullable q; };
int main(void){ struct vstream s={0}; long v=0x1234; vstream_add(&s,1,&v,sizeof v); struct vcursor c={0}; uint8_t t; struct p a={0}; int r=0; if(vstream_next(&s,&c,&t)&&vstream_get(&s,&c,&a,sizeof a)&&a.q) r=*a.q; vstream_free(&s); return r; }
