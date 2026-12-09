/* The loopback HTTP fixture of the S5 run vectors (design section 7.2).
 *
 * It binds two ports on 127.0.0.1 (port 0), prints `PLAIN TLS` as one line
 * on stdout, and serves one connection at a time until the gate script stops
 * it. The TLS port uses the vendored BearSSL with the key and certificate of
 * the U2 probe (probe/tls-probe.c: `localhost`, EC P-256, signed by the CA of
 * probe/tls-ca.crt.txt). The gate is the only client, and it uses loopback
 * only. The process ends by itself after LIFE_S seconds, so a gate that
 * stopped early leaves no server.
 *
 * Routes (each answer with a head has `Connection: close`):
 *   /ok        200, `X-Fixture: errand`, body `ok\n`
 *   /echo      200, `X-Method`, `X-Echo` (the request header `X-Test`, or
 *              `-`), body = the request body
 *   /chunked   200, chunked: `hello chunked world\n` in 3 chunks, with one
 *              chunk extension and one trailer
 *   /big       200, BIG_BYTES bytes `x`
 *   /redirect  302, `Location: /ok`, no body
 *   /stall     no answer: the fixture waits for the client to close
 *   /close     200 with `Content-Length: 10` and 4 body bytes, then the end
 *   /bad       bytes that are not a status line
 *   other      404
 * A HEAD request gets the head only. Bytes that are not an HTTP request get
 * `HTTP/1.1 400 Bad Request`.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "bearssl.h"

/* The server certificate and key of probe/tls-probe.c, byte for byte. */
static const char SERVER_CERT_PEM[] =
  "-----BEGIN CERTIFICATE-----\n"
  "MIIBgDCCASagAwIBAgIUV7GCef/mWMD4cLuztW05p/b1ufAwCgYIKoZIzj0EAwIw\n"
  "GTEXMBUGA1UEAwwOZXJyYW5kLXRlc3QtY2EwHhcNMjYxMjA4MDU1MjQ0WhcNNDYx\n"
  "MjAzMDU1MjQ0WjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjOPQIBBggq\n"
  "hkjOPQMBBwNCAARTlKRKKwpUBOAA9cg2vQpVAUwmbZUNOjjR6lvHly7Jqy16YuGL\n"
  "pTe0Nil0py1ONAP3o9Jv0ggVtZpl/BurhV39o1EwTzAMBgNVHRMBAf8EAjAAMA4G\n"
  "A1UdDwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDATAaBgNVHREEEzARggls\n"
  "b2NhbGhvc3SHBH8AAAEwCgYIKoZIzj0EAwIDSAAwRQIgRrkm4OsdkbbTtwW/QwHI\n"
  "Ymx62QXZ9ZVZ8A+yMSL3iToCIQDcWTysMPK6CSm3BNq+Y7yZ5hnsaGeIP+Yh2Imw\n"
  "qWnmoQ==\n"
  "-----END CERTIFICATE-----\n";

static const char SERVER_KEY_PEM[] =
  "-----BEGIN EC PRIVATE KEY-----\n"
  "MHcCAQEEIDeEFVTOICFTX/8vCeVgjY4cwMpVcOpQqcm0o6IQyoCcoAoGCCqGSM49\n"
  "AwEHoUQDQgAEU5SkSisKVATgAPXINr0KVQFMJm2VDTo40epbx5cuyastemLhi6U3\n"
  "tDYpdKctTjQD96PSb9IIFbWaZfwbq4Vd/Q==\n"
  "-----END EC PRIVATE KEY-----\n";

enum { REQ_CAP = 16384, BIG_BYTES = 4096, IO_TIMEOUT_S = 5, LIFE_S = 600 };

typedef struct {
  unsigned char data[2048];
  size_t len;
  int overflow;
} DerBuf;

typedef struct {
  int fd;
  br_sslio_context *io; /* NULL on the plain port */
} Conn;

typedef struct {
  char method[8];
  char path[64];
  size_t head_len; /* the bytes of the head, with the empty line */
  size_t body_len;
} Req;

static DerBuf g_cert_der;
static DerBuf g_key_der;
static br_skey_decoder_context g_skey; /* owns the key that g_ec points to */
static br_x509_certificate g_chain[1];
static const br_ec_private_key *g_ec;
static br_ssl_server_context g_sc;
static br_sslio_context g_ioc;
static unsigned char g_iobuf[BR_SSL_BUFSIZE_BIDI];
static unsigned char g_req[REQ_CAP];
static unsigned char g_big[BIG_BYTES];

static void der_append(void *ctx, const void *src, size_t len) {
  DerBuf *d = ctx;
  if (d->overflow || len > sizeof d->data - d->len) {
    d->overflow = 1;
    return;
  }
  memcpy(d->data + d->len, src, len);
  d->len += len;
}

/* Decodes the first PEM object of `pem` into `d`. Returns 0 on success. */
static int pem_decode(const char *pem, DerBuf *d) {
  br_pem_decoder_context pc;
  size_t len = strlen(pem);
  d->len = 0;
  d->overflow = 0;
  br_pem_decoder_init(&pc);
  while (len > 0) {
    size_t n = br_pem_decoder_push(&pc, pem, len);
    pem += n;
    len -= n;
    switch (br_pem_decoder_event(&pc)) {
      case BR_PEM_BEGIN_OBJ:
        br_pem_decoder_setdest(&pc, der_append, d);
        break;
      case BR_PEM_END_OBJ:
        return (!d->overflow && d->len > 0) ? 0 : -1;
      case BR_PEM_ERROR:
        return -1;
      default:
        break;
    }
  }
  return -1;
}

static int load_cred(void) {
  if (pem_decode(SERVER_CERT_PEM, &g_cert_der) != 0) return -1;
  if (pem_decode(SERVER_KEY_PEM, &g_key_der) != 0) return -1;
  br_skey_decoder_init(&g_skey);
  br_skey_decoder_push(&g_skey, g_key_der.data, g_key_der.len);
  if (br_skey_decoder_last_error(&g_skey) != 0) return -1;
  if (br_skey_decoder_key_type(&g_skey) != BR_KEYTYPE_EC) return -1;
  g_ec = br_skey_decoder_get_ec(&g_skey);
  if (g_ec == NULL) return -1;
  g_chain[0].data = g_cert_der.data;
  g_chain[0].data_len = g_cert_der.len;
  return 0;
}

/* The two BearSSL transport callbacks: -1 on an error and on the end. */
static int sock_read(void *ctx, unsigned char *buf, size_t len) {
  int fd = *(int *)ctx;
  for (;;) {
    ssize_t n = recv(fd, buf, len, 0);
    if (n > 0) return (int)n;
    if (n < 0 && errno == EINTR) continue;
    return -1;
  }
}

static int sock_write(void *ctx, const unsigned char *buf, size_t len) {
  int fd = *(int *)ctx;
  for (;;) {
    ssize_t n = send(fd, buf, len, 0);
    if (n > 0) return (int)n;
    if (n < 0 && errno == EINTR) continue;
    return -1;
  }
}

static int conn_read(Conn *c, unsigned char *buf, size_t cap) {
  if (c->io != NULL) return br_sslio_read(c->io, buf, cap);
  return sock_read(&c->fd, buf, cap);
}

static int conn_write(Conn *c, const void *src, size_t len) {
  const unsigned char *p = src;
  if (c->io != NULL) return br_sslio_write_all(c->io, p, len);
  while (len > 0) {
    int n = sock_write(&c->fd, p, len);
    if (n <= 0) return -1;
    p += n;
    len -= (size_t)n;
  }
  return 0;
}

/* `b` is a lower-case name. */
static int ci_eq(const unsigned char *a, const char *b, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) {
    unsigned char x = a[i];
    if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
    if (x != (unsigned char)b[i]) return 0;
  }
  return 1;
}

/* Finds the header `name` (lower case) in the head. The value has no
 * leading space. Returns 1 when the head has the header. */
static int find_header(const unsigned char *buf, size_t head, const char *name,
                       const unsigned char **val, size_t *val_len) {
  size_t nlen = strlen(name);
  size_t i = 0;
  while (i + 1 < head) {
    size_t eol = i;
    while (eol + 1 < head && !(buf[eol] == '\r' && buf[eol + 1] == '\n')) eol++;
    if (eol - i > nlen && buf[i + nlen] == ':' && ci_eq(buf + i, name, nlen)) {
      size_t v = i + nlen + 1;
      while (v < eol && (buf[v] == ' ' || buf[v] == '\t')) v++;
      *val = buf + v;
      *val_len = eol - v;
      return 1;
    }
    i = eol + 2;
  }
  return 0;
}

/* Returns the count of bytes through the empty line, or 0. */
static size_t find_head_end(const unsigned char *buf, size_t total) {
  size_t i;
  for (i = 0; i + 4 <= total; i++) {
    if (memcmp(buf + i, "\r\n\r\n", 4) == 0) return i + 4;
  }
  return 0;
}

/* Reads one request into g_req. Returns 0 when the request is complete, 1
 * when the bytes are not an HTTP request, -1 when the connection ended. */
static int read_request(Conn *c, Req *rq) {
  size_t total = 0;
  size_t head = 0;
  size_t i = 0;
  size_t n = 0;
  size_t want = 0;
  const unsigned char *val = NULL;
  size_t val_len = 0;
  while (head == 0) {
    int got;
    if (total == REQ_CAP) return 1;
    got = conn_read(c, g_req + total, REQ_CAP - total);
    if (got <= 0) return -1;
    total += (size_t)got;
    if (g_req[0] < 'A' || g_req[0] > 'Z') return 1;
    head = find_head_end(g_req, total);
  }
  while (i < head && g_req[i] != ' ' && n + 1 < sizeof rq->method) rq->method[n++] = (char)g_req[i++];
  rq->method[n] = '\0';
  if (i >= head || g_req[i] != ' ') return 1;
  i++;
  n = 0;
  while (i < head && g_req[i] != ' ' && g_req[i] != '\r' && n + 1 < sizeof rq->path) rq->path[n++] = (char)g_req[i++];
  rq->path[n] = '\0';
  if (i >= head || g_req[i] != ' ') return 1;
  if (find_header(g_req, head, "content-length", &val, &val_len)) {
    for (i = 0; i < val_len && val[i] >= '0' && val[i] <= '9' && want <= REQ_CAP; i++) {
      want = want * 10 + (size_t)(val[i] - '0');
    }
  }
  if (want > REQ_CAP - head) return 1;
  while (total - head < want) {
    int got = conn_read(c, g_req + total, REQ_CAP - total);
    if (got <= 0) return -1;
    total += (size_t)got;
  }
  rq->head_len = head;
  rq->body_len = want;
  return 0;
}

/* Writes a head with `Content-Length` and `Connection: close`, then the
 * body. `extra` is zero or more full header lines. */
static void send_answer(Conn *c, int head_only, const char *status, const char *extra,
                        const void *body, size_t body_len) {
  char head[512];
  int n = snprintf(head, sizeof head, "HTTP/1.1 %s\r\n%sContent-Length: %lu\r\nConnection: close\r\n\r\n",
                   status, extra, (unsigned long)body_len);
  if (n < 0 || (size_t)n >= sizeof head) return;
  if (conn_write(c, head, (size_t)n) != 0) return;
  if (!head_only && body_len > 0) (void)conn_write(c, body, body_len);
}

/* Answers the request. Returns 1 when the connection must end with no TLS
 * closure (the route /close), else 0. */
static int respond(Conn *c, const Req *rq) {
  static const char chunked[] =
    "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
    "6\r\nhello \r\n8;ext=1\r\nchunked \r\n6\r\nworld\n\r\n0\r\nX-Trailer: done\r\n\r\n";
  static const char part[] = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 10\r\n\r\npart";
  static const char bad[] = "errand fixture: not a status line\r\n\r\n";
  int head_only = strcmp(rq->method, "HEAD") == 0;
  if (strcmp(rq->path, "/ok") == 0) {
    send_answer(c, head_only, "200 OK", "Content-Type: text/plain\r\nX-Fixture: errand\r\n", "ok\n", 3);
    return 0;
  }
  if (strcmp(rq->path, "/echo") == 0) {
    char extra[256];
    const unsigned char *val = (const unsigned char *)"-";
    size_t val_len = 1;
    int n;
    (void)find_header(g_req, rq->head_len, "x-test", &val, &val_len);
    if (val_len > 64) val_len = 64;
    n = snprintf(extra, sizeof extra, "Content-Type: application/octet-stream\r\nX-Method: %s\r\nX-Echo: %.*s\r\n",
                 rq->method, (int)val_len, (const char *)val);
    if (n < 0 || (size_t)n >= sizeof extra) return 0;
    send_answer(c, head_only, "200 OK", extra, g_req + rq->head_len, rq->body_len);
    return 0;
  }
  if (strcmp(rq->path, "/chunked") == 0) {
    (void)conn_write(c, chunked, sizeof chunked - 1);
    return 0;
  }
  if (strcmp(rq->path, "/big") == 0) {
    send_answer(c, head_only, "200 OK", "Content-Type: text/plain\r\n", g_big, sizeof g_big);
    return 0;
  }
  if (strcmp(rq->path, "/redirect") == 0) {
    send_answer(c, head_only, "302 Found", "Location: /ok\r\n", "", 0);
    return 0;
  }
  if (strcmp(rq->path, "/stall") == 0) {
    while (conn_read(c, g_req, REQ_CAP) > 0) { }
    return 0;
  }
  if (strcmp(rq->path, "/close") == 0) {
    (void)conn_write(c, part, sizeof part - 1);
    return 1;
  }
  if (strcmp(rq->path, "/bad") == 0) {
    (void)conn_write(c, bad, sizeof bad - 1);
    return 0;
  }
  send_answer(c, head_only, "404 Not Found", "Content-Type: text/plain\r\n", "not found\n", 10);
  return 0;
}

static void serve(int fd, int tls) {
  static const char bad_request[] = "bad request\n";
  struct timeval tv;
  Conn c;
  Req rq;
  int rc;
  int abrupt = 0;
  tv.tv_sec = IO_TIMEOUT_S;
  tv.tv_usec = 0;
  (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  c.fd = fd;
  c.io = NULL;
  if (tls) {
    br_ssl_server_init_full_ec(&g_sc, g_chain, 1, BR_KEYTYPE_EC, g_ec);
    br_ssl_engine_set_buffer(&g_sc.eng, g_iobuf, sizeof g_iobuf, 1);
    br_ssl_server_reset(&g_sc);
    br_sslio_init(&g_ioc, &g_sc.eng, sock_read, &c.fd, sock_write, &c.fd);
    c.io = &g_ioc;
  }
  memset(&rq, 0, sizeof rq);
  rc = read_request(&c, &rq);
  if (rc == 0) {
    abrupt = respond(&c, &rq);
  } else if (rc == 1) {
    send_answer(&c, 0, "400 Bad Request", "Content-Type: text/plain\r\n", bad_request, sizeof bad_request - 1);
  }
  if (c.io != NULL) {
    if (abrupt) {
      (void)br_sslio_flush(c.io);
    } else {
      (void)br_sslio_close(c.io);
    }
  }
  /* Send FIN and read to the end, so the client gets all bytes and no RST. */
  (void)shutdown(fd, SHUT_WR);
  while (sock_read(&c.fd, g_req, REQ_CAP) > 0) { }
  (void)close(fd);
}

static int listen_loopback(int *port) {
  struct sockaddr_in a;
  socklen_t alen = sizeof a;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0;
  if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0 || listen(fd, 16) != 0 ||
      getsockname(fd, (struct sockaddr *)&a, &alen) != 0) {
    (void)close(fd);
    return -1;
  }
  *port = ntohs(a.sin_port);
  return fd;
}

int main(void) {
  struct pollfd pf[2];
  int plain_port = 0;
  int tls_port = 0;
  int plain_fd;
  int tls_fd;
  memset(g_big, 'x', sizeof g_big);
  if (load_cred() != 0) {
    fprintf(stderr, "http-fixture: bad key or certificate\n");
    return 1;
  }
  (void)signal(SIGPIPE, SIG_IGN);
  plain_fd = listen_loopback(&plain_port);
  tls_fd = listen_loopback(&tls_port);
  if (plain_fd < 0 || tls_fd < 0) {
    fprintf(stderr, "http-fixture: listen: %s\n", strerror(errno));
    return 1;
  }
  printf("%d %d\n", plain_port, tls_port);
  if (fflush(stdout) != 0) return 1;
  (void)alarm(LIFE_S);
  for (;;) {
    int i;
    pf[0].fd = plain_fd;
    pf[1].fd = tls_fd;
    pf[0].events = POLLIN;
    pf[1].events = POLLIN;
    pf[0].revents = 0;
    pf[1].revents = 0;
    if (poll(pf, 2, -1) < 0) {
      if (errno == EINTR) continue;
      return 1;
    }
    for (i = 0; i < 2; i++) {
      if ((pf[i].revents & POLLIN) != 0) {
        int fd = accept(pf[i].fd, NULL, NULL);
        if (fd >= 0) serve(fd, i == 1);
      }
    }
  }
}
