/* Exercise the real CLI and loopback protocol. Never contact a payment
   provider. The expected prices and body caps come from service/policy.lang. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "front/crypto.h"
#include "serve.h"
#include "service_test.h"

static Offer offers[3];
static char response[(2u << 20) + 4096];
static unsigned port;
static pid_t server;
static unsigned cases;

static void stop(void) {
  if (server > 0) {
    kill(server, SIGTERM);
    while (waitpid(server, NULL, 0) < 0 && errno == EINTR) {}
    server = 0;
  }
}

/* A nonzero `fixed` port must be the port that the server reports. */
static void start(int preview, const char *db, int once, unsigned fixed) {
  int p[2];
  struct pollfd ready;
  FILE *in;
  char line[100], tail, wanted[12];
  REQUIRE(snprintf(wanted, sizeof wanted, "%u", fixed) > 0);
  REQUIRE(server == 0 && pipe(p) == 0);
  server = fork();
  REQUIRE(server >= 0);
  if (server == 0) {
    const char *args[10];
    int i = 0;
    signal(SIGPIPE, SIG_DFL);
    close(p[0]);
    if (dup2(p[1], STDOUT_FILENO) < 0) _exit(126);
    close(p[1]);
    args[i++] = "langc";
    if (db) { args[i++] = "--db"; args[i++] = db; }
    args[i++] = "serve";
    args[i++] = "--port";
    args[i++] = wanted;
    if (preview) args[i++] = "--preview";
    if (once) args[i++] = "--once";
    args[i] = NULL;
#ifdef SERVICE_INLINE
    /* The sanitizer pass instruments the server and the three tools.
       The normal pass exercises option parsing in the actual CLI. */
    {
      int first = db ? 4 : 2;
      _exit(serve_run(db, i - first, (char **)(args + first), serve_tool));
    }
#else
    execv("build/langc", (char *const *)args);
    _exit(127);
#endif
  }
  close(p[1]);
  ready.fd = p[0];
  ready.events = POLLIN;
  REQUIRE(poll(&ready, 1, 10000) == 1);
  in = fdopen(p[0], "r");
  REQUIRE(in && fgets(line, sizeof line, in));
  REQUIRE(sscanf(line, "http://127.0.0.1:%u%c", &port, &tail) == 2);
  REQUIRE(port > 0 && port < 65536 && tail == '\n' && (!fixed || port == fixed));
  REQUIRE(fclose(in) == 0);
}

static int connect_local(void) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in addr;
  struct timeval timeout = {10, 0};
  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  REQUIRE(inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1);
  addr.sin_port = htons((unsigned short)port);
  REQUIRE(fd >= 0);
  REQUIRE(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0);
  REQUIRE(setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == 0);
  REQUIRE(connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0);
  return fd;
}

static void send_all(int fd, const char *s, size_t len) {
  while (len > 0) {
    ssize_t n = send(fd, s, len, 0);
    if (n < 0 && errno == EINTR) continue;
    REQUIRE(n > 0);
    s += n;
    len -= (size_t)n;
  }
}

/* The response headers and decoded body survive until the next request. */
static Item *receive(int fd, int status) {
  size_t n = 0, size;
  int code;
  char *body, *length;
  for (;;) {
    ssize_t got;
    REQUIRE(n < sizeof response - 1);
    got = recv(fd, response + n, sizeof response - n - 1, 0);
    if (got < 0 && errno == EINTR) continue;
    REQUIRE(got >= 0);
    if (got == 0) break;
    n += (size_t)got;
  }
  close(fd);
  response[n] = 0;
  REQUIRE(sscanf(response, "HTTP/1.1 %d", &code) == 1 && code == status);
  body = strstr(response, "\r\n\r\n");
  REQUIRE(body != NULL);
  body += 4;
  REQUIRE(strstr(response, "\r\nConnection: close\r\n"));
  REQUIRE(strstr(response, "\r\nCache-Control: no-store\r\n"));
  REQUIRE(strstr(response, "\r\nContent-Type: application/json\r\n"));
  length = strstr(response, "\r\nContent-Length: ");
  REQUIRE(length != NULL);
  REQUIRE(sscanf(length, "\r\nContent-Length: %zu", &size) == 1);
  REQUIRE(size == n - (size_t)(body - response));
  REQUIRE((status == 402) == (strstr(response, "\r\nPAYMENT-REQUIRED: ") != NULL));
  ++cases;
  return parse_json(body, size);
}

static Item *request(const char *method, const char *path, const char *extra,
                     const char *body, size_t sent, size_t declared, int status) {
  char header[1024];
  int fd = connect_local();
  int n = snprintf(header, sizeof header,
    "%s %s HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nContent-Length: %zu\r\n%s\r\n",
    method, path, port, declared, extra);
  REQUIRE(n > 0 && (size_t)n < sizeof header);
  send_all(fd, header, (size_t)n);
  send_all(fd, body, sent);
  shutdown(fd, SHUT_WR);
  return receive(fd, status);
}

static Item *post(int tool, const char *extra, const char *s, int status) {
  return request("POST", offers[tool].path, extra, s, strlen(s), strlen(s), status);
}

static void price(int tool, const char *extra) {
  const Offer *o = &offers[tool];
  char expected[128], *header, *end;
  unsigned char json[2048];
  size_t decoded;
  Item *offer, *resource, *a;
  Item *root = post(tool, extra, "sample", 402);
  snprintf(expected, sizeof expected, "0.%02u", o->cents);
  REQUIRE(equal(root, "priceUSD", 's', expected));
  REQUIRE(equal(root, "paymentEnabled", 'b', "false"));
  REQUIRE(equal(root, "error", 's', "Payments disabled"));
  REQUIRE(strstr(response, "\r\nPAYMENT-RESPONSE: ") == NULL);
  REQUIRE(equal(root, "path", 's', o->path));
  REQUIRE(strstr(response, "sample") == NULL);
  header = strstr(response, "\r\nPAYMENT-REQUIRED: ") + strlen("\r\nPAYMENT-REQUIRED: ");
  end = strstr(header, "\r\n");
  REQUIRE(end && (size_t)(end - header) <= sizeof json);
  REQUIRE(base64_decode(header, (size_t)(end - header), json, &decoded));
  root = parse_json((char *)json, decoded);
  REQUIRE(equal(root, "x402Version", 'i', "2"));
  resource = field(root, "resource");
  snprintf(expected, sizeof expected, "http://127.0.0.1:%u%s", port, o->path);
  REQUIRE(equal(resource, "url", 's', expected));
  REQUIRE(equal(resource, "mimeType", 's', "application/json"));
  a = field(root, "accepts");
  REQUIRE(a->count == 1);
  offer = element(a, 0);
  REQUIRE(equal(offer, "scheme", 's', "exact"));
  REQUIRE(equal(offer, "network", 's', "eip155:84532"));
  REQUIRE(equal(offer, "payTo", 's', "REPLACE_PAY_TO"));
  REQUIRE(equal(offer, "asset", 's', "REPLACE_ASSET"));
  REQUIRE(equal(offer, "maxTimeoutSeconds", 'i', "60"));
  snprintf(expected, sizeof expected, "%u", o->amount);
  REQUIRE(equal(offer, "amount", 's', expected));
}

/* A synthetic authorization and deterministic in-process facilitator.
   No network, key, wallet or real transaction is involved. */
static const char fixture[] =
  "{\"x402Version\":2,\"accepted\":{\"scheme\":\"exact\",\"network\":\"eip155:84532\","
  "\"amount\":\"20000\",\"asset\":\"REPLACE_ASSET\",\"payTo\":\"REPLACE_PAY_TO\","
  "\"maxTimeoutSeconds\":60,\"extra\":{\"name\":\"USDC\",\"version\":\"2\"}},"
  "\"payload\":{\"fixture\":true}}";
typedef enum {
  TOOL_OK,
  TOOL_REFUSED,
  TOOL_EMPTY,
  TOOL_OVER
} ToolResult;

static int phase, valid, settled;
static ToolResult work;

static int verify_fixture(void *ctx, const Payment *p) {
  Item *terms;
  REQUIRE(ctx == &phase && phase == 0);
  phase = 1;
  REQUIRE(p->length == strlen(fixture) && !memcmp(p->payload, fixture, p->length));
  REQUIRE(!strcmp(p->url, "http://127.0.0.1:7777/v1/check"));
  terms = parse_json(p->requirements, strlen(p->requirements));
  REQUIRE(equal(terms, "amount", 's', "20000") && equal(terms, "payTo", 's', "REPLACE_PAY_TO"));
  return valid;
}

static int run_fixture(ServiceTool tool, const char *db, const char *body, size_t len,
                       char *out, size_t cap, size_t *used) {
  REQUIRE(phase == 1 && tool == SERVICE_CHECK && !db && !len && !*body);
  phase = 2;
  *used = (size_t)snprintf(out, cap, "{\"result\":\"held\"}");
  switch (work) {
    case TOOL_OK: return 200;
    case TOOL_REFUSED: return 422;
    case TOOL_EMPTY: *used = 0; return 200;
    case TOOL_OVER: *used = cap; return 200;
  }
  return 500;
}

static int settle_fixture(void *ctx, const Payment *p, unsigned char tx[32]) {
  REQUIRE(ctx == &phase && phase == 2);
  REQUIRE(p->length == strlen(fixture) && !memcmp(p->payload, fixture, p->length));
  phase = 3;
  memset(tx, 1, 32);
  return settled;
}

/* `paid` selects a request with the fixture signature. Each 402 from a
   configured facilitator names its cause and reports payments as enabled. */
static void payment_case(int paid, int verify, ToolResult run, int settle, int want_phase, int status) {
  static const char *const refusal[] = {"Payment required", "Payment rejected", "", "Settlement failed"};
  Facilitator f = {&phase, verify_fixture, settle_fixture};
  Service service = {NULL, run_fixture, 0, &f};
  int pair[2];
  char header[1024], encoded[768], *receipt;
  Item *result;
  int n;
  phase = 0;
  valid = verify;
  work = run;
  settled = settle;
  REQUIRE(base64_encoded_len(strlen(fixture)) < sizeof encoded);
  base64_encode((const unsigned char *)fixture, strlen(fixture), encoded);
  encoded[base64_encoded_len(strlen(fixture))] = 0;
  n = snprintf(header, sizeof header,
    "POST /v1/check HTTP/1.1\r\nHost: 127.0.0.1:7777\r\n%s%s%s\r\n",
    paid ? "PAYMENT-SIGNATURE: " : "", paid ? encoded : "", paid ? "\r\n" : "");
  REQUIRE(n > 0 && (size_t)n < sizeof header && socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
  send_all(pair[0], header, (size_t)n);
  shutdown(pair[0], SHUT_WR);
  serve_step(pair[1], 7777, &service);
  close(pair[1]);
  result = receive(pair[0], status);
  REQUIRE(phase == want_phase);
  if (status == 200) REQUIRE(equal(result, "result", 's', "held"));
  else REQUIRE(strstr(response, "held") == NULL);
  if (status == 402) {
    REQUIRE(equal(result, "priceUSD", 's', "0.02"));
    REQUIRE(equal(result, "paymentEnabled", 'b', "true"));
    REQUIRE(phase != 2 && equal(result, "error", 's', refusal[phase]));
  }
  receipt = strstr(response, "\r\nPAYMENT-RESPONSE: ");
  REQUIRE((receipt != NULL) == (phase == 3));
  if (receipt) {
    char *end;
    unsigned char decoded[512];
    size_t len;
    receipt += strlen("\r\nPAYMENT-RESPONSE: ");
    end = strstr(receipt, "\r\n");
    REQUIRE(end && (size_t)(end - receipt) <= sizeof decoded);
    REQUIRE(base64_decode(receipt, (size_t)(end - receipt), decoded, &len));
    result = parse_json((char *)decoded, len);
    REQUIRE(equal(result, "success", 'b', status == 200 ? "true" : "false"));
    REQUIRE(equal(result, "network", 's', "eip155:84532"));
    REQUIRE(field(result, "transaction")->kind == 's');
    REQUIRE(strlen(field(result, "transaction")->value) == (status == 200 ? 66u : 0u));
  }
}

static void framing(void) {
  int i, fd;
  char *body = malloc(offers[0].limit + 1u);
  REQUIRE(body != NULL);
  memset(body, ' ', offers[0].limit + 1u);
  for (i = 0; i < 3; ++i) {
    size_t len = offers[i].limit;
    REQUIRE(len <= offers[0].limit);
    request("POST", offers[i].path, "", body, len, len, 402);
    /* Send the whole refused body. The peer must still read the status. */
    request("POST", offers[i].path, "", body, len + 1u, len + 1u, 413);
  }
  free(body);
  request("GET", "/v1/check", "", "", 0, 0, 405);
  REQUIRE(strstr(response, "\r\nAllow: POST\r\n"));
  request("POST", "/v1/check?x=1", "", "", 0, 0, 404);
  request("POST", "/v1/check/", "", "", 0, 0, 404);
  request("POST", "/v1/check", "", "x", 1, 2, 400);
  post(0, "Content-Length: 0\r\n", "", 400);
  post(0, "Host: localhost\r\n", "", 400);
  post(0, "Transfer-Encoding: chunked\r\n", "", 400);
  post(0, "Origin: https://example.invalid\r\n", "", 403);
  post(0, "Bad Header: 1\r\n", "", 400);
  post(0, "Expect: 100-continue\r\n", "", 417);
  fd = connect_local();
  send_all(fd, "POST /v1/check HTTP/1.1\r\n\r\n", strlen("POST /v1/check HTTP/1.1\r\n\r\n"));
  shutdown(fd, SHUT_WR);
  receive(fd, 400);
  /* A partial request has a finite lifetime. Recovery uses the next
     connection, including after a peer closes before the reply. */
  fd = connect_local();
  send_all(fd, "POST ", 5);
  receive(fd, 408);
  fd = connect_local();
  close(fd);
  {
    char large[8192];
    memset(large, 'a', sizeof large);
    fd = connect_local();
    send_all(fd, large, sizeof large);
    receive(fd, 431);
  }
  price(1, "");
}

/* Verify that a returned script is a real checked Entry. Only run the
   fixed test examples, never arbitrary HTTP input. */
static void port_case(const char *body, const char *expected) {
  Item *result = post(2, "Content-Type: text/plain\r\n", body, 200);
  Item *source = field(result, "source");
  Item *check = field(result, "check");
  char path[] = "build/port-XXXXXX";
  int fd = mkstemp(path), out[2], status;
  char buf[100];
  FILE *fp;
  pid_t child;
  size_t n;
  REQUIRE(source->kind == 's' && equal(check, "ok", 'b', "true"));
  REQUIRE(equal(element(field(check, "entries"), 0), "name", 's', "main"));
  REQUIRE(fd >= 0);
  fp = fdopen(fd, "w");
  REQUIRE(fp != NULL);
  REQUIRE(fputs(source->value, fp) >= 0 && fclose(fp) == 0);
  REQUIRE(pipe(out) == 0);
  child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    close(out[0]);
    if (dup2(out[1], STDOUT_FILENO) < 0) _exit(126);
    close(out[1]);
    execl("build/langc", "langc", "run", path, "main", (char *)NULL);
    _exit(127);
  }
  close(out[1]);
  fp = fdopen(out[0], "r");
  REQUIRE(fp != NULL);
  n = fread(buf, 1, sizeof buf, fp);
  REQUIRE(feof(fp) && fclose(fp) == 0);
  REQUIRE(waitpid(child, &status, 0) == child);
  REQUIRE(unlink(path) == 0);
  REQUIRE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  REQUIRE(n == strlen(expected) && memcmp(buf, expected, n) == 0);
}

static void preview(void) {
  Item *r;
  int status;
  char db[] = "build/lookup-XXXXXX";
  int fd = mkstemp(db);
  pid_t child;
  REQUIRE(fd >= 0 && close(fd) == 0);
  child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    if (!freopen("/dev/null", "w", stdout)) _exit(126);
    execl("build/langc", "langc", "--db", db, "add", "test/db/base.lang", (char *)NULL);
    _exit(127);
  }
  REQUIRE(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  start(1, db, 0, 0);
  price(0, "payment-signature: sample\r\n");
  price(1, "PAYMENT-SIGNATURE:\r\n");
  price(2, "X-PAYMENT: sample\r\n");
  r = post(0, "", "def ok : Nat := 7\n", 200);
  REQUIRE(equal(r, "schema", 's', "errand-check-v1") && equal(r, "ok", 'b', "true"));
  r = post(0, "", "def bad : Nat := missingThing\n", 200);
  REQUIRE(equal(r, "ok", 'b', "false"));
  REQUIRE(equal(element(field(r, "diagnostics"), 0), "code", 's', "NAME_UNKNOWN"));
  r = post(1, "", "Bit -> Bit", 200);
  REQUIRE(equal(element(field(r, "matches"), 0), "name", 's', "swap"));
  REQUIRE(field(post(1, "", "Nat -> Nat", 200), "matches")->count == 0);
  post(1, "", "bad type", 422);
  request("POST", offers[1].path, "", "Bit\0bad", 7, 7, 422);
  port_case("print('one')\nprint(\"two\")\n", "one\ntwo\n");
  port_case("echo '$x'\necho ''\necho '\"{ok}\"'", "$x\n\n\"{ok}\"\n");
  port_case("#!/usr/bin/env python3\nprint('café')\n", "café\n");
  port_case("#!/usr/bin/env bash\necho 'café'\nprintf '%s\\n' '-n'\n", "café\n-n\n");
  port_case("#!/bin/bash\nprintf '%s\\n' ''", "\n");
  port_case("printf '%s\\n' '42'", "42\n");
  post(2, "", "#!/bin/bash\nprint('bad')", 422);
  post(2, "", "#!/usr/bin/env python3\necho 'bad'", 422);
  post(2, "", "#!/bin/bash\n", 422);
  post(2, "", "printf '%d\\n' '3'", 422);
  post(2, "", "printf '%s\\n' \"$name\"", 422);
  request("POST", offers[2].path, "", "echo '\xff'", 8, 8, 422);
  post(2, "", "echo '-n'", 422);
  post(2, "", "print('ok')\necho 'bad'", 422);
  post(2, "", "echo 'a\\b'", 422);
  post(2, "", "print(x)", 422);
  post(2, "", "", 422);
  stop();
  REQUIRE(unlink(db) == 0);
  start(1, NULL, 1, 0);
  post(1, "", "Nat", 503);
  REQUIRE(waitpid(server, &status, 0) == server);
  server = 0;
  REQUIRE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

#ifndef SERVICE_INLINE
static void bad_options(void) {
  static const char *const invalid[][9] = {
    {"langc", "serve", "--port"},
    {"langc", "serve", "--port", "-1"},
    {"langc", "serve", "--port", "65536"},
    {"langc", "serve", "--port", "18446744073709551616"},
    {"langc", "serve", "--port", "1a"},
    {"langc", "serve", "--port", "0", "--port", "0"},
    {"langc", "serve", "--preview", "--preview"},
    {"langc", "serve", "--once", "--once"},
    {"langc", "serve", "--host", "localhost"},
    {"langc", "--kit", "serve"},
    {"langc", "--engine", "eval", "serve"},
    {"langc", "--db", "missing.db", "serve"},
    {"langc", "--db", "", "serve", "--preview"},
    {"langc", "--db", "one", "--db", "two", "serve", "--preview"}
  };
  size_t i;
  for (i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
    pid_t child = fork();
    int status;
    REQUIRE(child >= 0);
    if (child == 0) {
      alarm(5);
      if (!freopen("/dev/null", "w", stderr)) _exit(126);
      execv("build/langc", (char *const *)invalid[i]);
      _exit(127);
    }
    REQUIRE(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 2);
  }
  printf("S10: %zu invalid command lines refused\n", i);
}
#endif

int main(void) {
  FILE *in = fopen("build/service.catalog", "r");
  int i;
  char tail;
  REQUIRE(in != NULL);
  for (i = 0; i < 3; ++i) {
    Offer *o = &offers[i];
    REQUIRE(fscanf(in, "%39s %u %u %u", o->path, &o->cents, &o->amount, &o->limit) == 4);
    REQUIRE(o->cents == 2 && o->amount == o->cents * 10000u);
    REQUIRE(o->limit <= 1048576 && o->limit > 0);
  }
  REQUIRE(fscanf(in, " %c", &tail) == EOF && feof(in) && fclose(in) == 0);
  check_discovery(offers);
  REQUIRE(atexit(stop) == 0);
  signal(SIGPIPE, SIG_IGN);
  start(0, NULL, 0, 0);
  for (i = 0; i < 3; ++i) price(i, "");
  price(0, "PAYMENT-SIGNATURE: sample\r\n");
  framing();
  stop();
  /* The 408 and 431 replies end with the server closing first, so the
     port still has connections in TIME_WAIT. A restart must bind it. */
  start(0, NULL, 0, port);
  stop();
  preview();
  payment_case(0, 1, TOOL_OK, 1, 0, 402);
  payment_case(1, 0, TOOL_OK, 1, 1, 402);
  payment_case(1, 1, TOOL_REFUSED, 1, 2, 422);
  payment_case(1, 1, TOOL_EMPTY, 1, 2, 500);
  payment_case(1, 1, TOOL_OVER, 1, 2, 500);
  payment_case(1, 1, TOOL_OK, 0, 3, 402);
  payment_case(1, 1, TOOL_OK, 1, 3, 200);
#ifdef SERVICE_INLINE
  puts("S10: sanitized service and discovery checks passed");
#else
  bad_options();
  puts("S10: five discovery files passed");
#endif
  printf("S10: %u HTTP responses passed (seven with a test facilitator)\n", cases);
  return 0;
}
