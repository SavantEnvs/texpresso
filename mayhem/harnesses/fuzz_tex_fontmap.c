/* Font map (pdftex.map syntax) through tex_fontmap_load, then every entry is
 * iterated and looked up by name. As dvi_resmanager does, several maps are
 * loaded together: the input is pdftex.map and a fixed one-line kanjix.map
 * follows it. That keeps the table non-empty: an empty map is allocated with
 * no table and the first lookup dereferences NULL (tex_fontmap.c:289/321),
 * which would otherwise stop the empty input and every entry-less input. */
#include <stdint.h>
#include <stddef.h>
#include "mydvi.h"
#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  static const unsigned char kanjix[] = "cmr10 CMR10 <cmr10.pfb\n";
  fz_stream *stm[2] = { NULL, NULL };
  tex_fontmap *fm = NULL;
  fz_var(fm);
  fz_try(ctx)
  {
    stm[0] = fz_open_memory(ctx, data, size);
    stm[1] = fz_open_memory(ctx, kanjix, sizeof(kanjix) - 1);
    fm = tex_fontmap_load(ctx, stm, 2);
    if (fm) {
      unsigned index = 0;
      tex_fontmap_entry *e;
      volatile size_t acc = 0;
      while ((e = tex_fontmap_iter(fm, &index))) {
        if (e->pk_font_name) {
          tex_fontmap_entry *l = tex_fontmap_lookup(fm, e->pk_font_name);
          if (l) acc += l->hash;
        }
      }
      tex_fontmap_lookup(fm, "cmr10");
    }
  }
  fz_always(ctx)
  {
    if (fm) tex_fontmap_free(ctx, fm);
    /* The caller owns the streams (dvi_resmanager drops them the same way). */
    fz_drop_stream(ctx, stm[0]);
    fz_drop_stream(ctx, stm[1]);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
