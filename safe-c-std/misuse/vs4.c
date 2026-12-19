/* A size bigger than the local the payload is copied into. */
#include "vstream.h"
int main(void){ int m=5; struct vstream s={0}; vstream_add(&s,1,&m,sizeof m); struct vcursor c={0}; uint8_t t; int out=0; if(vstream_next(&s,&c,&t)) vstream_get(&s,&c,&out,64); vstream_free(&s); return out; }
