#include <stdlib.h>
struct pool;
struct pool *_Owned _Nullable pool_new(void);
void pool_reset(struct pool *_Resets_pool p);
void clear(struct pool *p) { pool_reset(p); }
