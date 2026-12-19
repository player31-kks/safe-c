/* A payload size past the end of the local it is copied from. */
#include "vstream.h"
int main(void){ int m=5; struct vstream s={0}; vstream_add(&s,1,&m,sizeof m+8); vstream_free(&s); return 0; }
