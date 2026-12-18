/* HTTP/1.1 on IPv4 loopback. One request per connection, one finite step
   per accept. No ambient database, payment verifier or network client. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "front/crypto.h"
#include "front/front.h"
#include "serve.h"

#define HEAD_CAP 8192u
#define OUTPUT_CAP (1u << 20)
#define IO_MS 5000
#define PRICE_USD_CENTS 2u

typedef struct {
  const char *path;
  ServiceTool tool;
  size_t cap;
} Route;

static const Route routes[] = {
  {"/v1/check", SERVICE_CHECK, SOURCE_MAX_BYTES},
  {"/v1/find-by-signature", SERVICE_FIND, 1024},
  {"/v1/port", SERVICE_PORT, 16384}
};

typedef struct {
  const Route *route;
  size_t length;
  int payment;
  char signature[HEAD_CAP + 1];
} Request;

typedef struct {
  int fd;
  int64_t deadline;
  size_t fuel;
} Channel;

static int64_t millis(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* A short transfer costs at least one byte of fuel. Bound retries even
   under repeated EINTR. All reads share one absolute deadline. */
static ssize_t transfer(Channel *c, char *buf, size_t len, int writing) {
  struct pollfd poller;
  poller.fd = c->fd;
  poller.events = writing ? POLLOUT : POLLIN;
  while (c->fuel) {
    int64_t now = millis();
    int rc;
    ssize_t n;
    --c->fuel;
    if (now < 0 || now >= c->deadline) return -2;
    rc = poll(&poller, 1, (int)(c->deadline - now));
    if (rc == 0) return -2;
    if (rc < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    n = writing ? send(c->fd, buf, len, 0) : recv(c->fd, buf, len, 0);
    if (n >= 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) return n;
  }
  return -2;
}

static int send_bytes(Channel *c, char *s, size_t n) {
  while (n) {
    ssize_t wrote = transfer(c, s, n, 1);
    if (wrote <= 0) return 0;
    n -= (size_t)wrote;
    s += wrote;
  }
  return 1;
}

static int decimal(const char *s, size_t *out) {
  size_t result = 0;
  if (!*s) return 0;
  while (*s) {
    unsigned d = (unsigned)(*s++ - '0');
    if (d > 9 || result > (SIZE_MAX - d) / 10) return 0;
    result = 10 * result + d;
  }
  *out = result;
  return 1;
}

static int token(const char *s) {
  if (!*s) return 0;
  for (; *s; ++s)
    if (!(*s >= 'a' && *s <= 'z') && !(*s >= 'A' && *s <= 'Z')
        && !(*s >= '0' && *s <= '9') && !strchr("!#$%&'*+-.^_\x60|~", *s)) return 0;
  return 1;
}

static char *next_line(char **src) {
  char *s = *src, *end = strstr(s, "\r\n");
  if (!end) return NULL;
  *end = 0;
  *src = end + 2;
  return s;
}

static int parse_head(char *s, size_t len, unsigned port, Request *r) {
  char host[32], *line, *path, *version;
  int seen_host = 0, seen_length = 0, post;
  size_t i;
  for (i = 0; i < len; ++i) {
    unsigned char ch = (unsigned char)s[i];
    if (ch == '\r' && i + 1 < len && s[i + 1] == '\n') ++i;
    else if ((ch < 32 && ch != '\t') || ch > 126) return 400;
  }
  line = next_line(&s);
  if (!line || strchr(line, '\t') || !(path = strchr(line, ' '))) return 400;
  *path++ = 0;
  if (!token(line) || *path != '/' || !(version = strchr(path, ' '))) return 400;
  *version++ = 0;
  if (strcmp(version, "HTTP/1.1")) return 400;
  post = strcmp(line, "POST") == 0;
  for (i = 0; i < sizeof routes / sizeof routes[0]; ++i)
    if (!strcmp(path, routes[i].path)) r->route = &routes[i];
  snprintf(host, sizeof host, "127.0.0.1:%u", port);
  while ((line = next_line(&s)) != NULL && *line) {
    char *value = strchr(line, ':'), *end;
    if (!value) return 400;
    *value++ = 0;
    if (!token(line)) return 400;
    value += strspn(value, " \t");
    end = value + strlen(value);
    while (end > value && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    if (!strcasecmp(line, "Host")) {
      if (seen_host || strcmp(value, host)) return 400;
      seen_host = 1;
    } else if (!strcasecmp(line, "Content-Length")) {
      if (seen_length || !decimal(value, &r->length)) return 400;
      seen_length = 1;
    } else if (!strcasecmp(line, "Transfer-Encoding")) return 400;
    else if (!strcasecmp(line, "Expect")) return 417;
    else if (!strcasecmp(line, "Origin")) return 403;
    else if (!strcasecmp(line, "Payment-Signature")) {
      r->payment = r->payment ? -1 : 1;
      memcpy(r->signature, value, strlen(value) + 1);
    } else if (!strcasecmp(line, "X-Payment")) r->payment = -1;
  }
  if (!line || !seen_host) return 400;
  if (!r->route) return 404;
  if (!post) return 405;
  return r->length > r->route->cap ? 413 : 200;
}

static int read_request(Channel *c, unsigned port, Request *r, char **body) {
  char head[HEAD_CAP + 1];
  size_t have = 0, cursor = 0, start, got;
  int status;
  for (;;) {
    ssize_t n;
    if (have == HEAD_CAP) return 431;
    n = transfer(c, head + have, HEAD_CAP - have, 0);
    if (n <= 0) return n == -2 ? 408 : 400;
    have += (size_t)n;
    while (cursor + 4 <= have && memcmp(head + cursor, "\r\n\r\n", 4)) ++cursor;
    if (cursor + 4 <= have) break;
  }
  start = cursor + 4;
  /* parse_head owns only the header. Preserve the first buffered body byte. */
  {
    char saved = start < have ? head[start] : 0;
    head[start] = 0;
    status = parse_head(head, start, port, r);
    head[start] = saved;
  }
  if (status != 200) return status;
  *body = malloc(r->length + 1);
  if (!*body) return 500;
  got = have - start < r->length ? have - start : r->length;
  memcpy(*body, head + start, got);
  while (got < r->length) {
    ssize_t n = transfer(c, *body + got, r->length - got, 0);
    if (n <= 0) return n == -2 ? 408 : 400;
    got += (size_t)n;
  }
  (*body)[r->length] = 0;
  return 200;
}

/* Quote only fixed, server-owned terms. The CLI has no adapter and the
   placeholder asset and recipient cannot receive funds. */
typedef struct {
  char url[128];
  char terms[384];
} Quote;

/* The cause of a 402. The CLI has no facilitator, so it gives PAY_OFF only. */
typedef enum { PAY_OFF, PAY_ABSENT, PAY_REJECTED, PAY_UNSETTLED } PayFault;

typedef struct {
  PayFault fault;
  int attempted;
  int success;
  unsigned char tx[32];
} Settlement;

static const char *pay_error(PayFault fault) {
  switch (fault) {
    case PAY_OFF: return "Payments disabled";
    case PAY_ABSENT: return "Payment required";
    case PAY_REJECTED: return "Payment rejected";
    case PAY_UNSETTLED: return "Settlement failed";
  }
  return "Payments disabled";
}

static int refuse(Settlement *receipt, PayFault fault) {
  receipt->fault = fault;
  return 402;
}

static int quote(const Route *route, unsigned port, Quote *q) {
  int n = snprintf(q->url, sizeof q->url, "http://127.0.0.1:%u%s", port, route->path);
  if (n < 0 || (size_t)n >= sizeof q->url) return 0;
  n = snprintf(q->terms, sizeof q->terms,
    "{\"scheme\":\"exact\",\"network\":\"eip155:84532\",\"amount\":\"%u\","
    "\"asset\":\"REPLACE_ASSET\",\"payTo\":\"REPLACE_PAY_TO\","
    "\"maxTimeoutSeconds\":60,\"extra\":{\"name\":\"USDC\",\"version\":\"2\"}}",
    PRICE_USD_CENTS * 10000u);
  return n > 0 && (size_t)n < sizeof q->terms;
}

static int payment_header(char *extra, size_t cap, const char *name, const char *json) {
  size_t off = strlen(extra), head = strlen(name), n = strlen(json);
  size_t encoded = base64_encoded_len(n);
  if (off + head + encoded + 3 > cap) return 0;
  memcpy(extra + off, name, head);
  base64_encode((const unsigned char *)json, n, extra + off + head);
  memcpy(extra + off + head + encoded, "\r\n", 3);
  return 1;
}

static int payment_headers(const Quote *q, const Settlement *s, int status, char *extra, size_t cap) {
  char plain[768];
  int n;
  if (status == 402) {
    n = snprintf(plain, sizeof plain,
      "{\"x402Version\":2,\"error\":\"%s\","
      "\"resource\":{\"url\":\"%s\",\"mimeType\":\"application/json\"},\"accepts\":[%s]}",
      pay_error(s->fault), q->url, q->terms);
    if (n < 0 || (size_t)n >= sizeof plain ||
        !payment_header(extra, cap, "PAYMENT-REQUIRED: ", plain)) return 0;
  }
  if (s->attempted) {
    char tx[67] = "";
    if (s->success) {
      memcpy(tx, "0x", 2);
      hex_encode(s->tx, sizeof s->tx, tx + 2);
      tx[66] = 0;
    }
    n = snprintf(plain, sizeof plain,
      "{\"success\":%s,\"network\":\"eip155:84532\",\"transaction\":\"%s\"%s}",
      s->success ? "true" : "false", tx, s->success ? "" : ",\"errorReason\":\"settlement_failed\"");
    if (n < 0 || (size_t)n >= sizeof plain ||
        !payment_header(extra, cap, "PAYMENT-RESPONSE: ", plain)) return 0;
  }
  return 1;
}

static const char *reason(int code) {
  switch (code) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 402: return "Payment Required";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 413: return "Content Too Large";
    case 417: return "Expectation Failed";
    case 422: return "Unprocessable Content";
    case 431: return "Request Header Fields Too Large";
    case 503: return "Service Unavailable";
    default: return "Internal Server Error";
  }
}

static void reply(Channel *c, const Route *route, const Quote *q, const Settlement *s,
                  int status, char *out, size_t len) {
  char head[2048], extra[1152] = "", message[256];
  int n;
  if (!payment_headers(q, s, status, extra, sizeof extra)) {
    status = 500;
    extra[0] = 0;
  }
  if (status != 200) {
    if (status == 402) {
      n = snprintf(message, sizeof message,
          "{\"path\":\"%s\",\"priceUSD\":\"0.%02u\",\"paymentEnabled\":%s,"
          "\"error\":\"%s\"}\n", route->path, PRICE_USD_CENTS,
          s->fault == PAY_OFF ? "false" : "true", pay_error(s->fault));
    } else {
      n = snprintf(message, sizeof message, "{\"status\":%d,\"error\":\"%s\"}\n",
                   status, reason(status));
    }
    if (n < 0 || (size_t)n >= sizeof message) return;
    out = message;
    len = (size_t)n;
  }
  n = snprintf(head, sizeof head,
      "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\nContent-Length: %zu\r\n"
      "Cache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n%s\r\n",
      status, reason(status), len, status == 405 ? "Allow: POST\r\n" : extra);
  c->deadline = millis() + IO_MS;
  c->fuel = sizeof head + len + 64;
  if (n > 0 && (size_t)n < sizeof head && send_bytes(c, head, (size_t)n)) send_bytes(c, out, len);
}

/* x402 authorization order. Keep the result private until settlement.
   Reject missing, duplicate and legacy signatures at the adapter boundary. */
static int invoke(const Service *service, const Request *r, const Quote *q, const char *body,
                  char **out, size_t *len, Settlement *receipt) {
  const Facilitator *f = service->facilitator;
  Payment p = {q->url, q->terms, NULL, 0};
  unsigned char decoded[HEAD_CAP];
  int status;
  if (service->preview) {
    if (r->payment) return refuse(receipt, PAY_OFF);
  } else {
    if (!f || !f->verify || !f->settle) return refuse(receipt, PAY_OFF);
    if (!r->payment) return refuse(receipt, PAY_ABSENT);
    if (r->payment != 1 || !r->signature[0] ||
        !base64_decode(r->signature, strlen(r->signature), decoded, &p.length))
      return refuse(receipt, PAY_REJECTED);
    p.payload = decoded;
    if (f->verify(f->ctx, &p) != 1) return refuse(receipt, PAY_REJECTED);
  }
  *out = malloc(OUTPUT_CAP + 1);
  if (!*out) return 500;
  status = service->invoke(r->route->tool, service->db, body, r->length, *out, OUTPUT_CAP + 1, len);
  if (status != 200) return status;
  if (!*len || *len > OUTPUT_CAP) return 500;
  if (!service->preview) {
    receipt->attempted = 1;
    receipt->success = f->settle(f->ctx, &p, receipt->tx) == 1;
    if (!receipt->success) return refuse(receipt, PAY_UNSETTLED);
  }
  return 200;
}

/* A close with unread request bytes sends a reset, and the peer can lose
   the reply. End the write side, then discard a bounded remainder. */
static void finish(Channel *c) {
  char sink[4096];
  size_t left = HEAD_CAP + SOURCE_MAX_BYTES + 64;
  ssize_t n = 1;
  if (shutdown(c->fd, SHUT_WR) < 0) return;
  c->deadline = millis() + IO_MS;
  c->fuel = left;
  while (left && n > 0) {
    n = transfer(c, sink, left < sizeof sink ? left : sizeof sink, 0);
    if (n > 0) left -= (size_t)n;
  }
}

void serve_step(int fd, unsigned port, const Service *service) {
  Channel c = {fd, millis() + IO_MS, HEAD_CAP + SOURCE_MAX_BYTES + 64};
  Request r = {0};
  Quote q = {{0}, {0}};
  Settlement receipt = {0};
  char *body = NULL, *out = NULL;
  size_t len = 0;
  int status, flags = fcntl(fd, F_GETFL);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return;
  status = read_request(&c, port, &r, &body);
  if (status == 200) {
    status = quote(r.route, port, &q) ? invoke(service, &r, &q, body, &out, &len, &receipt) : 500;
  }
  free(body);
  reply(&c, r.route, &q, &receipt, status, out, len);
  free(out);
  finish(&c);
}

int serve_run(const char *db, int argc, char **argv, ServiceFn *invoke_tool) {
  Service service = {db, invoke_tool, 0, NULL};
  struct sockaddr_in addr;
  socklen_t size = sizeof addr;
  size_t port = 0;
  int i, listener, port_set = 0, once = 0, preview = 0, reuse = 1;
  for (i = 0; i < argc; ++i) {
    if (!strcmp(argv[i], "--once") && !once) once = 1;
    else if (!strcmp(argv[i], "--preview") && !preview) preview = 1;
    else if (!strcmp(argv[i], "--port") && !port_set) {
      if (++i == argc || !decimal(argv[i], &port) || port > 65535) return -1;
      port_set = 1;
    } else return -1;
  }
  if (db && (!preview || !*db)) return -1;
  service.preview = preview;
  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  addr.sin_port = htons((unsigned short)port);
  if (inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) != 1 || signal(SIGPIPE, SIG_IGN) == SIG_ERR)
    return 2;
  listener = socket(AF_INET, SOCK_STREAM, 0);
  /* A closed connection can hold the port in TIME_WAIT. Let a restart
     with the same --port bind it. */
  if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) < 0
      || bind(listener, (struct sockaddr *)&addr, size) < 0
      || listen(listener, 8) < 0 || getsockname(listener, (struct sockaddr *)&addr, &size) < 0)
    goto failed;
  port = ntohs(addr.sin_port);
  if (printf("http://127.0.0.1:%u\n", (unsigned)port) < 0 || fflush(stdout)) goto failed;
  do {
    int fd = accept(listener, NULL, NULL);
    if (fd < 0) {
      if (errno == EINTR || errno == ECONNABORTED) continue;
      goto failed;
    }
    serve_step(fd, (unsigned)port, &service);
    close(fd);
    if (once) break;
  } while (1);
  close(listener);
  return 0;
failed:
  perror("langc serve");
  if (listener >= 0) close(listener);
  return 2;
}
