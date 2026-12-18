/* The loopback HTTP server. The guest Serve type uses stdin. */
#ifndef ERRAND_SERVE_H
#define ERRAND_SERVE_H

#include <stddef.h>

typedef enum {
  SERVICE_CHECK,
  SERVICE_FIND,
  SERVICE_PORT
} ServiceTool;

/* BODY has a sentinel NUL at LEN. On 200, OUT[0..USED) holds a complete
   JSON value. The host never executes the submission. */
typedef int ServiceFn(ServiceTool tool, const char *db, const char *body, size_t len,
                      char *out, size_t cap, size_t *used);

ServiceFn serve_tool;

/* A trusted adapter must validate the decoded PaymentPayload against
   both server-owned fields and reject replays. Only 1 means success.
   Settlement supplies the 32-byte transaction hash. The CLI provides
   no adapter. The test fixture has no network or wallet. */
typedef struct {
  const char *url;
  const char *requirements;
  const unsigned char *payload;
  size_t length;
} Payment;

typedef struct {
  void *ctx;
  int (*verify)(void *ctx, const Payment *payment);
  int (*settle)(void *ctx, const Payment *payment, unsigned char tx[32]);
} Facilitator;

typedef struct {
  const char *db;
  ServiceFn *invoke;
  int preview;
  const Facilitator *facilitator;
} Service;

/* The caller owns the connected socket and closes it after one step. */
void serve_step(int fd, unsigned port, const Service *service);

/* DB is NULL unless the operator provided --db. ARGV starts after serve.
   Return -1 for usage, 2 for a listener error or 0 after --once. */
int serve_run(const char *db, int argc, char **argv, ServiceFn *invoke);

#endif
