/* Editor protocol on stdin (EDITOR-PROTOCOL.md), mirroring main.c's stdin
 * loop: prot_parse splits the input into values, each command array element
 * is decoded by editor_parse. PROTOCOL_JSON selects the JSON syntax
 * (texpresso -json); otherwise the S-expression syntax. interpret_command
 * (static in main.c, drives the UI) is not reached. */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "prot_parser.h"
#include "editor.h"
#include "fuzz_common.h"

#ifndef PROTOCOL_JSON
#define PROTOCOL_JSON 0
#endif

#if PROTOCOL_JSON
/* Precondition for the JSON syntax, from the library's own contract:
 * EDITOR-PROTOCOL.md says `-json` makes the editor speak JSON (lists as JSON
 * arrays, atoms as JSON strings, "special characters are escaped using JSON
 * lexical conventions"), and json_parse (src/frontend/json_parser.c) handles
 * any byte that is not JSON with myabort() -> abort(): a syntax error is not
 * an error it recovers from, it ends the process. So the stream it is given
 * must be whitespace-separated RFC 8259 values; anything else is rejected
 * with -1 before the parser runs. An abort that still happens is json_parse
 * rejecting valid JSON, which is a real finding. Iterative (explicit stack)
 * so nesting depth cannot overflow the harness. */
static int is_json_ws(uint8_t c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
static int is_json_hex(uint8_t c)
{
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Parse one string starting at data[*i] == '"'. */
static int json_string(const uint8_t *d, size_t n, size_t *i)
{
  size_t k = *i + 1;
  while (k < n)
  {
    uint8_t c = d[k];
    if (c == '"') { *i = k + 1; return 1; }
    if (c < 0x20) return 0;
    if (c == '\\')
    {
      if (++k >= n) return 0;
      c = d[k];
      if (c == 'u')
      {
        if (k + 4 >= n) return 0;
        for (int j = 1; j <= 4; j++)
          if (!is_json_hex(d[k + j])) return 0;
        k += 4;
      }
      else if (!(c == '"' || c == '\\' || c == '/' || c == 'b' || c == 'f' ||
                 c == 'n' || c == 'r' || c == 't'))
        return 0;
    }
    k++;
  }
  return 0;
}

static int json_number(const uint8_t *d, size_t n, size_t *i)
{
  size_t k = *i;
#define DIG(x) ((x) >= '0' && (x) <= '9')
  if (k < n && d[k] == '-') k++;
  if (k >= n || !DIG(d[k])) return 0;
  if (d[k] == '0') k++;
  else while (k < n && DIG(d[k])) k++;
  if (k < n && d[k] == '.')
  {
    k++;
    if (k >= n || !DIG(d[k])) return 0;
    while (k < n && DIG(d[k])) k++;
  }
  if (k < n && (d[k] == 'e' || d[k] == 'E'))
  {
    k++;
    if (k < n && (d[k] == '+' || d[k] == '-')) k++;
    if (k >= n || !DIG(d[k])) return 0;
    while (k < n && DIG(d[k])) k++;
  }
#undef DIG
  *i = k;
  return 1;
}

static int json_literal(const uint8_t *d, size_t n, size_t *i, const char *lit)
{
  size_t len = 0;
  while (lit[len]) len++;
  if (n - *i < len) return 0;
  for (size_t j = 0; j < len; j++)
    if (d[*i + j] != (uint8_t)lit[j]) return 0;
  *i += len;
  return 1;
}

/* 1 iff data is a sequence of JSON values separated by optional whitespace. */
static int json_stream_valid(const uint8_t *d, size_t n)
{
  char *stk = malloc(n + 1); /* '[' or '{' per open container */
  if (!stk) return 0;
  size_t depth = 0, i = 0;
  int ok = 1;
  /* expect: 0 = a value, 1 = after a value, 2 = object key (or '}' if empty),
   * 3 = array element (or ']' if empty) */
  int expect = 0;
  for (;;)
  {
    while (i < n && is_json_ws(d[i])) i++;
    if (i >= n) break; /* closed-container check below */
    uint8_t c = d[i];
    if (expect == 1)
    {
      if (depth == 0) { expect = 0; continue; } /* next top-level value */
      if (c == ',') { i++; expect = stk[depth - 1] == '{' ? 4 : 0; continue; }
      if ((c == ']' && stk[depth - 1] == '[') || (c == '}' && stk[depth - 1] == '{'))
      { i++; depth--; expect = 1; continue; }
      ok = 0; break;
    }
    if (expect == 2 && c == '}') { i++; depth--; expect = 1; continue; }
    if (expect == 3 && c == ']') { i++; depth--; expect = 1; continue; }
    if (expect == 2 || expect == 4)
    {
      /* object key, then ':' */
      if (c != '"' || !json_string(d, n, &i)) { ok = 0; break; }
      while (i < n && is_json_ws(d[i])) i++;
      if (i >= n || d[i] != ':') { ok = 0; break; }
      i++;
      expect = 0;
      continue;
    }
    /* a value */
    if (c == '[' || c == '{') { stk[depth++] = (char)c; i++; expect = c == '[' ? 3 : 2; continue; }
    if (c == '"') ok = json_string(d, n, &i);
    else if (c == '-' || (c >= '0' && c <= '9')) ok = json_number(d, n, &i);
    else if (c == 't') ok = json_literal(d, n, &i, "true");
    else if (c == 'f') ok = json_literal(d, n, &i, "false");
    else if (c == 'n') ok = json_literal(d, n, &i, "null");
    else ok = 0;
    if (!ok) break;
    expect = 1;
  }
  /* End of input: every container must be closed, and no key/element pending. */
  if (ok && depth != 0) ok = 0;
  free(stk);
  return ok;
}
#endif

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
#if PROTOCOL_JSON
  if (!json_stream_valid(data, size)) return -1;
#endif
  fz_context *ctx = fuzz_new_context();
  if (!ctx) return 0;
  vstack *stack = NULL;
  fz_var(stack);
  fz_try(ctx)
  {
    /* As main.c:1170 does; a process-wide setting, but the same value for every input. */
    editor_set_protocol(PROTOCOL_JSON ? EDITOR_JSON : EDITOR_SEXP);
    prot_parser parser;
    prot_initialize(&parser, PROTOCOL_JSON);
    stack = vstack_new(ctx);
    const char *ptr = (const char *)data, *lim = (const char *)data + size;
    while ((ptr = prot_parse(ctx, &parser, stack, ptr, lim)))
    {
      val cmds = vstack_get_values(ctx, stack);
      int n_cmds = val_array_length(ctx, stack, cmds);
      for (int i = 0; i < n_cmds; i++)
      {
        val cmd = val_array_get(ctx, stack, cmds, i);
        struct editor_command out;
        editor_parse(ctx, stack, cmd, &out);
      }
    }
  }
  fz_always(ctx)
  {
    if (stack) vstack_free(ctx, stack);
  }
  fz_catch(ctx) {}
  fuzz_drop_context(ctx);
  return 0;
}
