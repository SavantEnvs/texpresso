/* Functional oracle for texpresso's parsers. Prints what the public APIs
 * decode from a known input so test.sh can diff it against golden output.
 *   txp_oracle sexp|json <file>   editor protocol -> decoded editor_command
 *   txp_oracle enc <file>         .enc            -> code: glyph name
 *   txp_oracle map <file>         font map        -> entries + lookups
 *   txp_oracle tfm <file>         .tfm            -> metrics
 *   txp_oracle dvi <file>         .dvi/.xdv       -> pages, dimensions, rendered bbox
 *   txp_oracle synctex <file>     SyncTeX         -> pages, inputs, forward search */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mydvi.h"
#include "prot_parser.h"
#include "editor.h"
#include "incdvi.h"
#include "synctex.h"

/* Resources for the dvi mode, from the cases directory (the cwd). */
static fz_stream *case_file(fz_context *ctx, void *env, dvi_reskind kind, const char *name)
{
  const char *path = NULL;
  if (kind == RES_MAP && !strncmp(name, "pdftex", 6)) path = "test.map";
  if (kind == RES_TFM && !strncmp(name, "cmr10", 5)) path = "tiny.tfm";
  return path ? fz_open_file(ctx, path) : NULL;
}

static void print_cmd(struct editor_command *c)
{
  switch (c->tag)
  {
    case EDIT_OPEN:
      printf("open path=%s length=%d base64=%d data=%.*s\n", c->open.path, c->open.length,
             c->open.base64, c->open.length, c->open.data);
      break;
    case EDIT_CLOSE: printf("close path=%s\n", c->close.path); break;
    case EDIT_CHANGE:
      printf("change path=%s base=%d length=%d data=%.*s", c->change.path, c->change.base,
             c->change.length, c->change.length, c->change.data);
      if (c->change.base == BASE_RANGE)
        printf(" range=%d:%d-%d:%d\n", c->change.range.start_line, c->change.range.start_char,
               c->change.range.end_line, c->change.range.end_char);
      else
        printf(" offset=%d remove=%d\n", c->change.span.offset, c->change.span.remove);
      break;
    case EDIT_THEME:
      printf("theme bg=%.2f,%.2f,%.2f fg=%.2f,%.2f,%.2f\n", c->theme.bg[0], c->theme.bg[1],
             c->theme.bg[2], c->theme.fg[0], c->theme.fg[1], c->theme.fg[2]);
      break;
    case EDIT_SYNCTEX_FORWARD:
      printf("synctex-forward path=%s line=%d\n", c->synctex_forward.path, c->synctex_forward.line);
      break;
    case EDIT_MOVE_WINDOW:
      printf("move-window %.1f %.1f %.1f %.1f\n", c->move_window.x, c->move_window.y,
             c->move_window.w, c->move_window.h);
      break;
    case EDIT_STAY_ON_TOP: printf("stay-on-top %d\n", c->stay_on_top.status); break;
    default: printf("tag %d\n", (int)c->tag); break;
  }
}

static char *slurp(const char *path, size_t *len)
{
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); exit(2); }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *buf = malloc(n + 1);
  if (fread(buf, 1, n, f) != (size_t)n) { perror(path); exit(2); }
  fclose(f);
  buf[n] = 0;
  *len = n;
  return buf;
}

int main(int argc, char **argv)
{
  if (argc != 3) { fprintf(stderr, "usage: %s sexp|json|enc|map <file>\n", argv[0]); return 2; }
  fz_context *ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);
  size_t len;
  char *data = slurp(argv[2], &len);
  int rc = 0;
  fz_try(ctx)
  {
    if (!strcmp(argv[1], "sexp") || !strcmp(argv[1], "json"))
    {
      editor_set_protocol(!strcmp(argv[1], "json") ? EDITOR_JSON : EDITOR_SEXP);
      prot_parser p;
      prot_initialize(&p, !strcmp(argv[1], "json"));
      vstack *st = vstack_new(ctx);
      const char *ptr = data, *lim = data + len;
      while ((ptr = prot_parse(ctx, &p, st, ptr, lim)))
      {
        val cmds = vstack_get_values(ctx, st);
        int n = val_array_length(ctx, st, cmds);
        for (int i = 0; i < n; i++)
        {
          struct editor_command c;
          if (editor_parse(ctx, st, val_array_get(ctx, st, cmds, i), &c))
            print_cmd(&c);
          else
            printf("invalid\n");
        }
      }
      vstack_free(ctx, st);
    }
    else if (!strcmp(argv[1], "enc"))
    {
      fz_stream *stm = fz_open_memory(ctx, (unsigned char *)data, len);
      tex_enc *enc = tex_enc_load(ctx, stm);
      for (int i = 0; i < 256; i++)
      {
        const char *n = tex_enc_get(enc, i);
        if (n && strcmp(n, ".notdef")) printf("%d: %s\n", i, n);
      }
      tex_enc_free(ctx, enc);
      fz_drop_stream(ctx, stm);
    }
    else if (!strcmp(argv[1], "map"))
    {
      fz_stream *stm[1] = { fz_open_memory(ctx, (unsigned char *)data, len) };
      tex_fontmap *fm = tex_fontmap_load(ctx, stm, 1);
      const char *names[] = { "cmr10", "cmbx12", "ptmr8r", "missing" };
      for (int i = 0; i < 4; i++)
      {
        tex_fontmap_entry *e = tex_fontmap_lookup(fm, names[i]);
        if (!e) { printf("%s: (none)\n", names[i]); continue; }
        printf("%s: ps=%s enc=%s file=%s snippet=%s\n", e->pk_font_name,
               e->ps_font_name ? e->ps_font_name : "-",
               e->enc_file_name ? e->enc_file_name : "-",
               e->font_file_name ? e->font_file_name : "-",
               e->ps_snippet ? e->ps_snippet : "-");
      }
      tex_fontmap_free(ctx, fm);
      fz_drop_stream(ctx, stm[0]);
    }
    else if (!strcmp(argv[1], "tfm"))
    {
      fz_stream *stm = fz_open_memory(ctx, (unsigned char *)data, len);
      tex_tfm *t = tex_tfm_load(ctx, stm);
      printf("checksum=%08X design=%.3f chars=%d..%d space=%.4f quad=%.4f\n", tex_tfm_checksum(t),
             fixed_double(tex_tfm_design_size(t)), tex_tfm_first_char(t), tex_tfm_last_char(t),
             fixed_double(tex_tfm_space(t)), fixed_double(tex_tfm_quad(t)));
      for (int c = tex_tfm_first_char(t); c <= tex_tfm_last_char(t); c++)
        printf("char %d: w=%.4f h=%.4f d=%.4f\n", c, fixed_double(tex_tfm_char_width(t, c)),
               fixed_double(tex_tfm_char_height(t, c)), fixed_double(tex_tfm_char_depth(t, c)));
      tex_tfm_free(ctx, t);
      fz_drop_stream(ctx, stm);
    }
    else if (!strcmp(argv[1], "dvi"))
    {
      dvi_reshooks hooks = { NULL, case_file, NULL };
      fz_buffer *buf = fz_new_buffer_from_copied_data(ctx, (unsigned char *)data, len);
      incdvi_t *d = incdvi_new(ctx, hooks);
      incdvi_update(ctx, d, buf);
      int pages = incdvi_page_count(d);
      printf("pages=%d scale=%.4f\n", pages, incdvi_tex_scale_factor(d));
      for (int i = 0; i < pages; i++)
      {
        float w, h;
        incdvi_page_dim(d, buf, i, &w, &h, NULL);
        fz_display_list *dl = fz_new_display_list(ctx, fz_make_rect(0, 0, w, h));
        fz_device *dev = fz_new_list_device(ctx, dl);
        incdvi_render_page(ctx, d, buf, i, dev);
        fz_close_device(ctx, dev);
        fz_drop_device(ctx, dev);
        fz_rect r = fz_bound_display_list(ctx, dl);
        printf("page %d: %.2fx%.2f bbox=%.2f,%.2f,%.2f,%.2f\n", i, w, h, r.x0, r.y0, r.x1, r.y1);
        fz_drop_display_list(ctx, dl);
      }
      incdvi_free(ctx, d);
      fz_drop_buffer(ctx, buf);
    }
    else if (!strcmp(argv[1], "synctex"))
    {
      fz_buffer *buf = fz_new_buffer_from_copied_data(ctx, (unsigned char *)data, len);
      synctex_t *stx = synctex_new(ctx);
      synctex_update(ctx, stx, buf);
      printf("pages=%d inputs=%d\n", synctex_page_count(stx), synctex_input_count(stx));
      for (int i = 0; i < synctex_page_count(stx); i++)
      {
        int bop, eop;
        synctex_page_offset(ctx, stx, i, &bop, &eop);
        printf("page %d: bop=%d eop=%d\n", i, bop, eop);
      }
      synctex_set_target(stx, 0, "./simple.tex", 14);
      int page = -1, x = 0, y = 0;
      int found = synctex_find_target(ctx, stx, buf, &page, &x, &y);
      printf("forward: found=%d page=%d x=%d y=%d\n", found, page, x, y);
      synctex_free(ctx, stx);
      fz_drop_buffer(ctx, buf);
    }
    else
      rc = 2;
  }
  fz_catch(ctx)
  {
    printf("error: %s\n", fz_caught_message(ctx));
  }
  free(data);
  fz_drop_context(ctx);
  return rc;
}
