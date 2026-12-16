/* TeX font metrics (.tfm) through tex_tfm_load and every public accessor. */
#include <stdint.h>
#include <stddef.h>
#include "mydvi.h"
#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  fz_stream *stm = NULL;
  tex_tfm *tfm = NULL;
  fz_var(stm);
  fz_var(tfm);
  fz_try(ctx)
  {
    stm = fz_open_memory(ctx, data, size);
    tfm = tex_tfm_load(ctx, stm);
    if (tfm) {
      volatile double acc = tex_tfm_checksum(tfm);
      acc += fixed_double(tex_tfm_design_size(tfm)) + fixed_double(tex_tfm_space(tfm))
           + fixed_double(tex_tfm_space_stretch(tfm)) + fixed_double(tex_tfm_space_shrink(tfm))
           + fixed_double(tex_tfm_quad(tfm)) + fixed_double(tex_tfm_ascent(tfm))
           + fixed_double(tex_tfm_descent(tfm));
      int first = tex_tfm_first_char(tfm), last = tex_tfm_last_char(tfm);
      for (int c = first; c <= last; c++)
        acc += fixed_double(tex_tfm_char_width(tfm, c)) + fixed_double(tex_tfm_char_height(tfm, c))
             + fixed_double(tex_tfm_char_depth(tfm, c)) + fixed_double(tex_tfm_italic_corr(tfm, c));
    }
  }
  fz_always(ctx)
  {
    if (tfm) tex_tfm_free(ctx, tfm);
    fz_drop_stream(ctx, stm);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
