/* A cursor whose fields were set by hand reads nothing out of bounds. */
#include "vstream.h"
int main(void){ int m=5; struct vstream s={0}; vstream_add(&s,1,&m,sizeof m); struct vcursor c={1000,3}; uint8_t t=0; int out=0; while(vstream_next(&s,&c,&t)) vstream_get(&s,&c,&out,sizeof out); c.at=5; vstream_get(&s,&c,&out,sizeof out); vstream_free(&s); return 0; }
