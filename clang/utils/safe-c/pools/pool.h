// A bump allocator. Its body is trusted (__unsafe), like malloc's; code that uses it is checked.
#include <stdlib.h>
#include <string.h>

struct chunk { struct chunk *_Owned _Nullable prev; size_t used; char data[4096]; };
struct pool { struct chunk *_Owned _Nullable head; };

struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));
