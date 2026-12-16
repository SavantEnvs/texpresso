/* SyncTeX stream through the incremental synctex parser: synctex_update over
 * the whole buffer, backward search (synctex_scan) on every page, and a
 * forward search (synctex_set_target + synctex_find_target) for the first
 * input file. */
#include <stdint.h>
#include <stddef.h>
#include "synctex.h"
#include "fuzz_common.h"

#define MAX_PAGES 64

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  fz_buffer *buf = NULL;
  synctex_t *stx = NULL;
  fz_var(buf);
  fz_var(stx);
  fz_try(ctx)
  {
    buf = fz_new_buffer_from_copied_data(ctx, data, size);
    stx = synctex_new(ctx);
    synctex_update(ctx, stx, buf);
    int pages = synctex_page_count(stx);
    if (pages > MAX_PAGES) pages = MAX_PAGES;
    for (int page = 0; page < pages; page++)
      synctex_scan(ctx, stx, buf, "doc", page, 100, 100);
    synctex_set_target(stx, 0, "simple.tex", 1);
    int page, x, y;
    synctex_find_target(ctx, stx, buf, &page, &x, &y);
  }
  fz_always(ctx)
  {
    if (stx) synctex_free(ctx, stx);
    fz_drop_buffer(ctx, buf);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
