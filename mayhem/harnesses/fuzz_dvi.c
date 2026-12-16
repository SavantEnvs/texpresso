/* DVI/XDV document through the incremental DVI interpreter, the way
 * engine_dvi.c opens a .dvi/.xdv file: incdvi_update over the whole file,
 * then incdvi_page_dim + incdvi_render_page into a display list for every
 * page. The resource hooks never open a path named by the document: they
 * serve a small embedded font map (pdftex.map), encoding (8r.enc) and TFM
 * (for cmr10 and cmbx10) from memory, and nothing else. */
#include <stdint.h>
#include <stddef.h>
#include "incdvi.h"
#include "fuzz_common.h"
#include "fuzz_resources.h"

#define MAX_PAGES 64

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  fz_buffer *buf = NULL;
  incdvi_t *dvi = NULL;
  fz_var(buf);
  fz_var(dvi);
  fz_try(ctx)
  {
    dvi_reshooks hooks = { .env = NULL, .open_file = embedded_file, .free_env = NULL };
    buf = fz_new_buffer_from_copied_data(ctx, data, size);
    dvi = incdvi_new(ctx, hooks);
    incdvi_update(ctx, dvi, buf);
    int pages = incdvi_page_count(dvi);
    if (pages > MAX_PAGES) pages = MAX_PAGES;
    for (int page = 0; page < pages; page++)
    {
      float width, height;
      incdvi_page_dim(dvi, buf, page, &width, &height, NULL);
      fz_display_list *dl = NULL;
      fz_device *dev = NULL;
      fz_var(dl);
      fz_var(dev);
      fz_try(ctx)
      {
        dl = fz_new_display_list(ctx, fz_make_rect(0, 0, width, height));
        dev = fz_new_list_device(ctx, dl);
        incdvi_render_page(ctx, dvi, buf, page, dev);
        fz_close_device(ctx, dev);
      }
      fz_always(ctx)
      {
        fz_drop_device(ctx, dev);
        fz_drop_display_list(ctx, dl);
      }
      fz_catch(ctx) {}
    }
  }
  fz_always(ctx)
  {
    if (dvi) incdvi_free(ctx, dvi);
    fz_drop_buffer(ctx, buf);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
