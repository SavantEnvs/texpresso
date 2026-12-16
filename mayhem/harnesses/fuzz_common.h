/* Shared helpers for the texpresso fuzz harnesses. */
#ifndef FUZZ_COMMON_H
#define FUZZ_COMMON_H
#include <stdlib.h>
#include <string.h>
#include <mupdf/fitz.h>

/* Each input gets a fresh mupdf context whose allocator records every live
 * block, and fuzz_drop_context frees whatever the input left behind. Some
 * public objects have no destructor (tex_vf_free is declared in mydvi.h but
 * never defined; the resource manager never frees VFs), so without this the
 * process would grow input after input. Blocks still come from malloc, so
 * ASan sees every overflow and use-after-free as usual. */
typedef struct fuzz_block {
  struct fuzz_block *prev, *next;
  size_t size;
  size_t pad;
} fuzz_block;

static fuzz_block fuzz_live = { &fuzz_live, &fuzz_live, 0, 0 };

static void *fuzz_malloc(void *user, size_t size)
{
  (void)user;
  /* Zeroed: tex_enc_load grows its buffer by one byte and then scans for a NUL
   * it never writes (tex_enc.c:43-64). ASan fills new heap memory with 0xbe, so
   * every .enc input (and every DVI that loads an encoding) would stop at the
   * same overflow; it is reported once and not worth finding on every input.
   * ASan has no uninitialized-read check, so zeroing hides nothing else. */
  fuzz_block *b = calloc(1, sizeof(fuzz_block) + size);
  if (!b) return NULL;
  b->size = size;
  b->next = fuzz_live.next;
  b->prev = &fuzz_live;
  fuzz_live.next->prev = b;
  fuzz_live.next = b;
  return b + 1;
}

static void fuzz_free(void *user, void *ptr)
{
  (void)user;
  if (!ptr) return;
  fuzz_block *b = (fuzz_block *)ptr - 1;
  b->prev->next = b->next;
  b->next->prev = b->prev;
  free(b);
}

static void *fuzz_realloc(void *user, void *ptr, size_t size)
{
  if (!ptr) return fuzz_malloc(user, size);
  if (size == 0) { fuzz_free(user, ptr); return NULL; }
  fuzz_block *old = (fuzz_block *)ptr - 1;
  void *n = fuzz_malloc(user, size);
  if (!n) return NULL;
  if (old->size < size) {
    memcpy(n, ptr, old->size);
    memset((char *)n + old->size, 0, size - old->size);
  } else
    memcpy(n, ptr, size);
  fuzz_free(user, ptr);
  return n;
}

static fz_alloc_context fuzz_alloc = { NULL, fuzz_malloc, fuzz_realloc, fuzz_free };

static void fuzz_quiet(void *user, const char *msg) { (void)user; (void)msg; }

/* Parse errors are mupdf exceptions; warnings/errors are silenced. */
static fz_context *fuzz_new_context(void)
{
  fz_context *ctx = fz_new_context(&fuzz_alloc, NULL, FZ_STORE_DEFAULT);
  if (ctx) {
    fz_set_warning_callback(ctx, fuzz_quiet, NULL);
    fz_set_error_callback(ctx, fuzz_quiet, NULL);
  }
  return ctx;
}

static void fuzz_drop_context(fz_context *ctx)
{
  fz_drop_context(ctx);
  while (fuzz_live.next != &fuzz_live)
    fuzz_free(NULL, fuzz_live.next + 1);
}
#endif
