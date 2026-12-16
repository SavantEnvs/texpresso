/* PostScript encoding vector (.enc, as loaded for RES_ENC) through tex_enc_load. */
#include <stdint.h>
#include <stddef.h>
#include "mydvi.h"
#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  fz_stream *stm = NULL;
  tex_enc *enc = NULL;
  fz_var(stm);
  fz_var(enc);
  fz_try(ctx)
  {
    stm = fz_open_memory(ctx, data, size);
    enc = tex_enc_load(ctx, stm);
    volatile size_t total = 0;
    for (int i = 0; i < 256; i++) {
      const char *name = tex_enc_get(enc, (uint8_t)i);
      if (name) total += strlen(name);
    }
  }
  fz_always(ctx)
  {
    if (enc) tex_enc_free(ctx, enc);
    fz_drop_stream(ctx, stm);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
