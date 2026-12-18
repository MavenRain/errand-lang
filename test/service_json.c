/* Small test DOM. Use the compiler's JSON grammar and reject duplicate
   keys. All the expected strings in these files are free of NUL bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "front/json.h"
#include "service_test.h"

static Item nodes[8192];
static char strings[2u << 20], scratch[2u << 20];
static size_t used, bytes;

void service_fail(const char *file, int line, const char *test) {
  fprintf(stderr, "%s:%d: failed: %s\n", file, line, test);
  exit(1);
}

static const char *copy(const char *s, size_t n) {
  char *p = strings + bytes;
  REQUIRE(n < sizeof strings - bytes && memchr(s, 0, n) == NULL);
  memcpy(p, s, n);
  p[n] = 0;
  bytes += n + 1;
  return p;
}

static Item *node(void *ctx, char kind, const char *value) {
  Item *v;
  (void)ctx;
  REQUIRE(used < sizeof nodes / sizeof nodes[0]);
  v = &nodes[used++];
  memset(v, 0, sizeof *v);
  v->kind = kind;
  v->value = value;
  return v;
}

static void *j_null(void *ctx) { return node(ctx, 'n', "null"); }
static void *j_bool(void *ctx, int b) { return node(ctx, 'b', b ? "true" : "false"); }
static void *j_int(void *ctx, const char *s, size_t n) { return node(ctx, 'i', copy(s, n)); }
static void *j_dec(void *ctx, const char *s, size_t n) { return node(ctx, 'd', copy(s, n)); }
static void *j_text(void *ctx, const char *s, size_t n) { return node(ctx, 's', copy(s, n)); }
static void *j_array(void *ctx) { return node(ctx, 'a', NULL); }
static void *j_object(void *ctx) { return node(ctx, 'o', NULL); }
static void *j_end(void *ctx, void *v) { (void)ctx; return v; }

static void *j_push(void *ctx, void *list, void *val) {
  Item *a = list;
  (void)ctx;
  if (a->last != NULL) a->last->next = val;
  else a->head = val;
  a->last = val;
  ++a->count;
  return a;
}

static void *j_key(void *ctx, void *obj, const char *s, size_t len, int *dup) {
  Item *key = j_text(ctx, s, len);
  Item *v;
  *dup = 0;
  for (v = ((Item *)obj)->head; v; v = v->next)
    if (strcmp(v->key, key->value) == 0) *dup = 1;
  return key;
}

static void *j_put(void *ctx, void *obj, void *key, void *val) {
  ((Item *)val)->key = ((Item *)key)->value;
  return j_push(ctx, obj, val);
}

Item *parse_json(const char *text, size_t len) {
  JsonSink sink = {NULL, j_null, j_bool, j_int, j_dec, j_text, j_array,
                   j_push, j_end, j_object, j_key, j_put, j_end};
  JsonError err;
  Item *root;
  used = bytes = 0;
  REQUIRE(len <= sizeof scratch);
  root = json_parse(text, len, scratch, &sink, &err);
  REQUIRE(root != NULL);
  return root;
}

Item *field(Item *obj, const char *key) {
  Item *v;
  REQUIRE(obj->kind == 'o');
  for (v = obj->head; v; v = v->next) if (strcmp(v->key, key) == 0) return v;
  service_fail(__FILE__, __LINE__, key);
  return NULL;
}

Item *element(Item *array, size_t index) {
  Item *v;
  REQUIRE(array->kind == 'a' && index < array->count);
  for (v = array->head; index; --index) v = v->next;
  return v;
}

int equal(Item *obj, const char *key, char kind, const char *value) {
  Item *v = field(obj, key);
  return v->kind == kind && v->value != NULL && strcmp(v->value, value) == 0;
}
