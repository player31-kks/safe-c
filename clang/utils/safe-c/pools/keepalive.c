#include "pool.h"

struct host { char name[64]; };

// A connection lives across many requests; a request's pool is freed when the request ends.
struct conn {
  struct pool *_Owned _Nullable pool;                 // lives as long as the TCP connection
  struct host *_Nullable _In_pool_of(pool) last_host; // remembered for the next request
};

struct request {
  struct pool *_Owned _Nullable pool;                 // freed at the end of each request
  struct host *_Nullable _In_pool_of(pool) host;      // parsed into the request pool
};

void handle(struct conn *c, struct request *r) {
  if (!r->pool)
    return;
  r->host = pool_alloc(r->pool, sizeof(struct host));
  if (!r->host)
    return;
  // ... parse the Host header into r->host ...
  // Fixed: copy it into the connection pool.
  if (c->pool) {
    c->last_host = pool_alloc(c->pool, sizeof(struct host));
    if (c->last_host)
      *c->last_host = *r->host;
  }
}
