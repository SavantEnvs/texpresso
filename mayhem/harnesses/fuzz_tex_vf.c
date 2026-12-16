/* TeX virtual font (.vf) through tex_vf_load. Font definitions inside the VF
 * are resolved by a resource manager with the in-memory hooks of
 * fuzz_resources.h (cmr10/cmbx10 TFM, pdftex.map, 8r.enc). */
#include <stdint.h>
#include <stddef.h>
#include "mydvi.h"
#include "fuzz_common.h"
#include "fuzz_resources.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  dvi_resmanager *rm = NULL;
  fz_stream *stm = NULL;
  tex_vf *vf = NULL;
  fz_var(rm);
  fz_var(stm);
  fz_var(vf);
  fz_try(ctx)
  {
    dvi_reshooks hooks = { .env = NULL, .open_file = embedded_file, .free_env = NULL };
    rm = dvi_resmanager_new(ctx, hooks);
    stm = fz_open_memory(ctx, data, size);
    vf = tex_vf_load(ctx, rm, stm);
    if (vf) {
      volatile double acc = tex_vf_default_font(vf);
      for (int c = 0; c < 256; c++) {
        tex_vf_char *ch = tex_vf_get(vf, c);
        if (ch && ch->dvi_length)
          acc += ch->dvi[0] + ch->dvi[ch->dvi_length - 1] + fixed_double(ch->width);
      }
    }
  }
  fz_always(ctx)
  {
    /* No tex_vf_free exists (declared, never defined): fuzz_drop_context frees the VF. */
    fz_drop_stream(ctx, stm);
    if (rm) dvi_resmanager_free(ctx, rm);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
