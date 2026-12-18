/* Shared assertions for the S10 wire and discovery tests. */
#ifndef ERRAND_SERVICE_TEST_H
#define ERRAND_SERVICE_TEST_H

#include <stddef.h>

#define REQUIRE(test) ((test) ? (void)0 : service_fail(__FILE__, __LINE__, #test))
void service_fail(const char *file, int line, const char *test);

typedef struct {
  char path[40];
  unsigned cents;
  unsigned amount;
  unsigned limit;
} Offer;

void check_discovery(const Offer offers[3]);

typedef struct Item Item;
struct Item {
  char kind;  /* o object, a array, s string, i integer, d decimal, b bool, n null */
  const char *value;
  const char *key;
  Item *head, *last, *next;
  size_t count;
};

/* The next parse releases all handles from the previous call. */
Item *parse_json(const char *text, size_t len);
Item *field(Item *obj, const char *key);
Item *element(Item *array, size_t index);
int equal(Item *obj, const char *key, char kind, const char *value);

#endif
