# nginx CVEs of 2026

Ten memory bugs fixed in nginx 1.30.7 / 1.31.9 (2026-11-18) and 1.30.9 / 1.31.11 (2026-12-09), each reduced to a small
program and ported to Safe C. Every CVE id here is named in nginx's CHANGES with its fix commit.

Each directory has three files:

- `bug.c`: plain C, the vulnerable code path rewritten small with nginx's names and structure, and a `main` with the
  input that triggers it. `-DFIXED` applies the upstream fix.
- `bug-safe.c`: the same code in Safe C, written the way a port would first write it.
- `fix-safe.c`: the Safe C version with the upstream fix, plus whatever Safe C made the port change.

`ngx_plain.h` and `ngx_safe.h` are the pool and buffer for each (see [The pool](#the-pool)).

```sh
bash ../run.sh       # Safe C: each bug-safe.c does what expect.txt says, each fix-safe.c builds and exits 0
bash asan.sh         # each bug.c shows its error under ASan (../../ref-flags) and runs clean with -DFIXED
```

| CVE | Bug | nginx | Safe C | Error | What the port changes |
|---|---|---|---|---|---|
| 2026-123007 | integer wrap, then reading past a buffer | `ngx_http_v2.c` `ngx_http_v2_state_window_update`, `ngx_http_v2_filter_module.c` `ngx_http_v2_send_chain` | run time | `Bounds check failed: indexing above upper bound in 'shadow.start[p]'` | `stream->connection` passed as a parameter; buffer positions as offsets |
| 2026-123633 | use after free (connection drained) | `ngx_http_v2.c` `ngx_http_v2_create_stream` | compile time | `'h2c' is used after the call to 'ngx_get_connection' on line 68` | connections in a cycle passed by pointer; h2c owned by its connection; h2c looked up again after the call |
| 2026-121810 | use after free (connection drained) | `ngx_event_quic_streams.c` `ngx_quic_create_stream` | compile time | `'qc' is used after the call to 'ngx_quic_create_stream' on line 76` | the same, and a stream names its QUIC connection by index |
| 2026-113425 | use after free (session freed) | `ngx_mail_auth_http_module.c` `ngx_mail_auth_http_init` | compile time | `'data' stores a borrow, which nothing can end when its owner does; ...` | the auth_http connection keeps a `pool.h` handle to the session |
| 2026-141133 | uninitialized memory sent to the client | `ngx_file.c` `ngx_get_full_name` | not caught; the bytes are 0 | none | none: memory from the pool starts zeroed |
| 2026-137663 | use after free (request count dropped twice) | `ngx_http_request.c` `ngx_http_finalize_connection` | compile time | `'main' stores a borrow, which nothing can end when its owner does; ...` | requests in a `pool.h` pool; `r->main` and `c->data` are handles |
| 2026-141132 | heap overflow (length counted with other links) | `ngx_http_variables.c` `ngx_http_variable_unknown_header`, `ngx_http_fastcgi_module.c` `ngx_http_fastcgi_create_request` | run time | `Bounds check failed` | `next` is an index; the link is made through the last index, not a pointer to `next` |
| 2026-141128 | wrong type (handler restored after keepalive) | `ngx_event_openssl.c` `ngx_ssl_handle_recv` | compile time | `'ngx_http_request_t' ... holds pointers, and as a 'void *' kept here its bytes could be overwritten ...` | `c->data` is a struct with one nullable owner per type |
| 2026-141135 | use after free (connection drained in the OCSP callback) | `ngx_event_quic.c` `ngx_quic_new_connection` | **not caught** | none | none: OpenSSL's `void *` argument goes through `__unsafe` helpers |
| 2026-141138 | heap overflow (atom read after the buffer was refilled) | `ngx_http_mp4_module.c` `ngx_http_mp4_read_atom`, `ngx_http_mp4_update_mdhd_atom` | run time | `Bounds check failed` | atom fields by offset (a struct cannot be laid over the bytes); positions as offsets |

Totals: 5 refused at compile time, 3 stopped at run time, 1 harmless (zeroed), 1 not caught. Each `fix-safe.c` builds
and runs.

## The pool

Most of these use after frees are a pool freed while something still points into it. Part of this pattern can be
written in Safe C and part cannot.

What works: a pool that owns its blocks, with `ngx_palloc(pool, n)` returning a borrow of the pool. Using that memory
after `ngx_destroy_pool(pool)` is refused: `'p' is used after it was passed to 'ngx_destroy_pool' on line 28`. Byte
buffers from the pool, carried in `_View`s, work. `ngx_safe.h` is this pool.

What does not, without `__unsafe`:

1. A struct from the pool. `ngx_pcalloc` returns `void *`, and `converting 'void *__bidi_indexable _Nullable' to
   'sess_t *__bidi_indexable' can treat memory as the wrong type`.
2. Pool memory kept in a field, which is how nginx uses it (`c->data`, `r->main`, `peer->data`, h2c and qc in
   `c->pool`). The smallest case:
   ```c
   typedef struct { int x; } sess_t;
   typedef struct { sess_t *data; } conn_t;   /* c->data = s, with s from c->pool */
   ```
   `'data' stores a borrow, which nothing can end when its owner does; ...`. A `_View` cannot be a field either
   (`a '_View' lives only in locals and parameters`).
3. A struct laid over pool bytes (mp4 atoms): `a pointer cast has no ownership rule`.
4. The cycle as a global: a global holds no owner, so the connections are in a cycle passed by pointer.

So a port does not keep nginx's pool. A struct nginx puts in a pool becomes an `_Owned` field of the struct that owns
the pool, back pointers become indexes or `pool.h` handles, and pointers into buffers become offsets. Use after free
is then caught in two ways:

- **A borrow held across a call that may free its owner** (123633, 121810) is refused at compile time, at the line
  nginx reads freed memory. But the checker does not know the reusable flag, so it refuses the fixed logic the same
  way (`bug-safe.c -DFIXED` gives the same error). What makes `fix-safe.c` compile is looking the connection up again
  after the call and checking for null. That lookup would have stopped the bug without the upstream fix (the bug
  logic with it runs, exit 0, connection closed).
- **A back pointer** (113425, 137663) is refused when declared. With the handle the port uses instead, the bug logic
  runs and the stale handle finds nothing (exit 0, session or request already freed, no memory error).

In both, Safe C catches the bug by refusing nginx's design, not by spotting the bug. The port it forces is safe.

## Not caught, or caught only partly

- **CVE-2026-141135, not caught.** The QUIC connection is freed from OpenSSL's OCSP status callback. OpenSSL is a plain C
  library and passes the callback the `void *` nginx gave it; [adoption.md](../../../../../safe-c-docs/adoption.md)
  turns that back into a typed pointer with a one-line `__unsafe` function. The handshake call does not take the
  cycle, so the checker keeps `qc` valid across it, and the callback frees it through the cycle it got from the
  `void *`. `bug-safe.c` is accepted and runs; built as plain C with `safec.h` under ASan it shows the
  heap-use-after-free (`asan.sh`). Passing the cycle to the handshake wrapper would make this a compile-time
  refusal, but nothing makes the port do that. The plan in later.md for callbacks (`__attribute__((callback(...)))`)
  would be where this belongs.
- **CVE-2026-141133, not caught, but nothing leaks.** Copying a name with a null byte in it leaves part of the copy
  unwritten. Safe C allocates with `calloc`, so the client gets zeros where nginx sends old heap memory. No error is
  reported. A pool that reuses its blocks (`ngx_reset_pool`) would leak old bytes again.
- **CVE-2026-141128, caught by refusing the design.** A `void *` that is a request or an `ngx_http_connection_t` is
  refused. The port's typed `c->data` makes the restored handler find no request (the bug logic runs, exit 0). With
  `c->data` as an `_Unchecked void *` and the adoption.md helpers, the wrong-type read would be inside `__unsafe` and
  unchecked (not tried).
- **123633, 121810, 113425, 137663: caught, but the fixed logic is refused too** (see [The pool](#the-pool)).
- **CVE-2026-141132.** nginx links headers through a pointer to the last `next` field (`ph`). Safe C refuses that, for
  an unrelated reason: `'ph' is written through after it points to different things on different paths`. After the
  port links through an index, the overflow traps at run time.
- **CVE-2026-123007.** The wrapped check itself is not an error (unsigned arithmetic wraps by definition); the bounds
  check stops the read that follows. Reaching it takes 2^32 + 2 accepted WINDOW_UPDATE frames, which the driver
  applies in one step; `-DLOOP` sends them one by one (about 5 s).

## Other findings

- Copying a `_View` through a pointer is refused with a message that does not fit: `typedef struct _View { unsigned
  char *__counted_by(n) p; size_t n; } buf; ... buf s = *in;` gives `this copies bytes that hold owners; move them
  one by one`. The view holds no owners. The port builds the copy field by field.
- `ngx_cpystrn(dst, src, n)` reads at most `n - 1` bytes of `src`, and nginx calls it with the source's length plus 1.
  Annotating `src` as `__counted_by(n)` traps on every call; it is `__counted_by(n - 1)`.

## What this does not show

- These are reductions, a few dozen lines each, written knowing the bug. The real code paths are longer, and in nginx
  the freeing call is often several frames away.
- The Safe C versions were written after the bug was known. Where the port had a choice (pointer, index, handle,
  `_Unchecked`), the README says which was taken and what the others would do.
- Stopped means the worker traps: an attacker gets a crash, not memory.

The reductions are rewritten from nginx (BSD-2-Clause; Copyright (C) Igor Sysoev, Copyright (C) Nginx, Inc.), keeping
its names and structure.
