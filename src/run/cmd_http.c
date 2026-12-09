/* Slice S5 B11 (network) commands: systemTrust and httpRequest (design
   sections 2.6, 4.5, 5.1, 5.3 and 6.7). Each OS call goes through
   src/run/shim.h. No memory request after start step 6: the buffers below are
   static and BearSSL has no malloc. */
#define _POSIX_C_SOURCE 200809L

#include "run/run.h"
#include "run/shim.h"
#include "front/script.h"

#include <bearssl.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* One BearSSL client at a time (section 5.1). */
static br_ssl_client_context http_tls_client;
static br_x509_minimal_context http_tls_x509;
static unsigned char http_tls_iobuf[BR_SSL_BUFSIZE_BIDI];
/* Decoded trust anchors of one request: the table, then the names and keys. */
static br_x509_trust_anchor http_trust_table[TRUST_MAX_ANCHORS];
static unsigned char http_trust_scratch[TRUST_SCRATCH_BYTES];

/* Section 5.1: RUN_TLS_BYTES is the sum of the three BearSSL sizes. */
typedef char http_tls_bytes_is_sum[
    (sizeof(br_ssl_client_context) + sizeof(br_x509_minimal_context) +
     sizeof(http_tls_iobuf) == RUN_TLS_BYTES) ? 1 : -1];
typedef char http_trust_table_fits[
    (sizeof(http_trust_table) <= TRUST_TABLE_BYTES) ? 1 : -1];
typedef char http_trust_scratch_fits[
    (sizeof(http_trust_scratch) <= TRUST_SCRATCH_BYTES) ? 1 : -1];

/* Section 6.7: the fixed path list of systemTrust, in this sequence. */
#define TRUST_PATH_COUNT 3u
static const char *const TRUST_PATHS[TRUST_PATH_COUNT] = {
  "/etc/ssl/cert.pem",
  "/etc/ssl/certs/ca-certificates.crt",
  "/etc/pki/tls/certs/ca-bundle.crt"
};

static int errno_or_eio(void) {
  return errno != 0 ? errno : EIO;
}

/* Opens PATH for reading. Returns the descriptor, or -1 with the errno in
   *ERR_OUT. EINTR makes the call again (section 4.5: not an interrupt point). */
static int trust_open(const char *path, int *err_out) {
  for (;;) {
    int fd = sh_open(path, O_RDONLY | O_CLOEXEC, 0);
    if (fd >= 0)
      return fd;
    if (errno != EINTR) {
      *err_out = errno_or_eio();
      return -1;
    }
  }
}

/* The PEM source of systemTrust: the file in RUN_IO_SCRATCH_BYTES chunks. */
typedef struct {
  int fd;
  int err;        /* errno of a read fault, else 0 */
  int over;       /* the file has more bytes than the cap */
  uint64_t total; /* file bytes read */
  uint64_t cap;
} TrustFile;

static int trust_file_next(void *ctx, const unsigned char **buf, size_t *len) {
  TrustFile *f = (TrustFile *)ctx;
  for (;;) {
    ssize_t n = sh_read(f->fd, run_io_scratch, sizeof run_io_scratch);
    if (n > 0) {
      f->total += (uint64_t)n;
      if (f->total > f->cap) {
        f->over = 1;
        return -1;
      }
      *buf = run_io_scratch;
      *len = (size_t)n;
      return 1;
    }
    if (n == 0)
      return 0;
    if (errno != EINTR) {
      f->err = errno_or_eio();
      return -1;
    }
  }
}

/* Reads the open bundle FD into REGION as canonical TrustAnchors bytes.
   Sets *CODE (section 6.7, 0 for none), *OVER and *OUT_LEN. */
static void trust_load(int fd, uint64_t cap, unsigned char *region, size_t cap_sz,
                       uint32_t *code, int *over, size_t *out_len) {
  struct stat st;
  TrustFile f;
  int rc;

  do {
    rc = sh_fstat(fd, &st);
  } while (rc != 0 && errno == EINTR);
  if (rc != 0) {
    *code = 1000u + (uint32_t)errno_or_eio();
    return;
  }
  if (st.st_size > 0 && (uint64_t)st.st_size > cap) {
    *over = 1;
    return;
  }
  f.fd = fd;
  f.err = 0;
  f.over = 0;
  f.total = 0u;
  f.cap = cap;
  rc = script_trust_parse_pem_stream(trust_file_next, &f, region, cap_sz, out_len);
  if (f.over || rc == TRUST_ERR_SPACE)
    *over = 1;
  else if (f.err != 0)
    *code = 1000u + (uint32_t)f.err;
  else if (rc == TRUST_ERR_EMPTY)
    *code = 2u;
  else if (rc == TRUST_ERR_TOO_MANY)
    *code = 3u;
  else if (rc != TRUST_OK)
    *code = 1000u + (uint32_t)EIO;
}

const Value *run_cmd_system_trust(RunState *r, uint64_t cap) {
  Machine *m = r->m;
  const char *env_path = getenv("SSL_CERT_FILE");
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  const Value *coded;
  size_t cap_sz = 0u;
  size_t out_len = 0u;
  uint32_t code = 0u;
  int over = 0;

  /* The ledger check comes before the first effect (section 5.3). */
  if (cap <= (uint64_t)SIZE_MAX) {
    cap_sz = (size_t)cap;
    region = world_begin(&r->world, cap_sz);
  }
  if (region == NULL) {
    over = 1;
  } else {
    int fd = -1;
    int e = 0;
    if (env_path != NULL) {
      /* Q-S5-7: only that file. */
      fd = trust_open(env_path, &e);
    } else {
      size_t i;
      for (i = 0u; i < TRUST_PATH_COUNT && fd < 0; i++) {
        fd = trust_open(TRUST_PATHS[i], &e);
        if (fd < 0 && e != ENOENT && e != ENOTDIR)
          break;
      }
    }
    if (fd < 0) {
      code = (e == ENOENT || e == ENOTDIR) ? 1u : 1000u + (uint32_t)e;
    } else {
      trust_load(fd, cap, region, cap_sz, &code, &over, &out_len);
      (void)sh_close(fd);
    }
    if (code == 0u && !over) {
      committed = world_commit(&r->world, out_len);
      if (committed == NULL) {
        world_abort(&r->world);
        diag_fail(m->diag, "OOM", r->entry_name, "world commit failed");
        return NULL;
      }
    } else {
      world_abort(&r->world);
    }
  }

  run_count_command(r);
  run_grant(r);
  if (over) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, 0u), NULL, NULL);
  } else if (code != 0u) {
    coded = val_make(m, OP_INL, 0, 1, val_nat(m, code), NULL, NULL);
  } else {
    const Value *raw = val_bytes(m, committed, out_len);
    const Value *anchors =
        raw == NULL ? NULL : val_make(m, OP_TRUST_ANCHORS_OF, 0, 1, raw, NULL, NULL);
    coded = anchors == NULL ? NULL : val_make(m, OP_INR, 0, 1, anchors, NULL, NULL);
  }
  return coded == NULL ? NULL : run_decode(r, r->def_resp_trust, coded);
}

/* The fault response of httpRequest: inl (pair CODE NUM). The pair 0 0 is
   capOver (sections 1.5 and 6.7). */
static const Value *http_fault(RunState *r, uint32_t code, uint32_t num) {
  Machine *m = r->m;
  const Value *pair =
      val_make(m, OP_PAIR, 0, 2, val_nat(m, code), val_nat(m, num), NULL);
  const Value *coded = pair == NULL ? NULL : val_make(m, OP_INL, 0, 1, pair, NULL, NULL);
  return coded == NULL ? NULL : run_decode(r, r->def_resp_http, coded);
}

/* Outcome of an httpRequest transport run. */
typedef enum {
  HTTP_RES_OK,
  HTTP_RES_OVER,
  HTTP_RES_ERR,
  HTTP_RES_INTERRUPTED,
  HTTP_RES_CLOCK_FAIL
} HttpResKind;

typedef struct {
  HttpResKind kind;
  uint32_t err_code;
  uint32_t err_num;
  const char *clock_msg;
} HttpResult;

static void http_set_err(HttpResult *res, uint32_t code, uint32_t num) {
  res->kind = HTTP_RES_ERR;
  res->err_code = code;
  res->err_num = num;
}

static int http_is_connect_err(int e) {
  if (e == ECONNREFUSED || e == ENETUNREACH || e == EHOSTUNREACH ||
      e == EADDRNOTAVAIL || e == ENETDOWN)
    return 1;
#ifdef EHOSTDOWN
  if (e == EHOSTDOWN)
    return 1;
#endif
  return 0;
}

static void http_set_io_errno(HttpResult *res, int e) {
  if (e == ETIMEDOUT)
    http_set_err(res, 5u, 0u);
  else if (e == ECONNRESET || e == EPIPE || e == ENOTCONN)
    http_set_err(res, 6u, 0u);
  else
    http_set_err(res, 8u, (uint32_t)e);
}

static int poll_timeout_from_deadline(uint64_t now_ns, uint64_t deadline_ns,
                                      uint64_t max_ms) {
  uint64_t rem_ns;
  uint64_t rem_ms;
  if (now_ns >= deadline_ns)
    return 0;
  rem_ns = deadline_ns - now_ns;
  rem_ms = rem_ns / 1000000ULL + (rem_ns % 1000000ULL != 0u ? 1u : 0u);
  if (rem_ms == 0u)
    rem_ms = 1u;
  if (rem_ms > max_ms)
    rem_ms = max_ms;
  return (int)rem_ms;
}

/* S2 interrupt, handler deadline and request deadline check (sections 2.6 and 4.5). */
static int http_check_state(RunState *r, uint64_t deadline_ns, HttpResult *res) {
  uint64_t now_ns = 0u;
  if (run_sig_pending(r)) {
    run_drain_wake_pipe(r);
    res->kind = HTTP_RES_INTERRUPTED;
    return 0;
  }
  if (!run_monotonic_ns(&now_ns)) {
    res->kind = HTTP_RES_CLOCK_FAIL;
    res->clock_msg = "CLOCK_MONOTONIC failed in httpRequest";
    return 0;
  }
  if (run_handler_expired(r, now_ns)) {
    res->kind = HTTP_RES_INTERRUPTED;
    return 0;
  }
  if (now_ns >= deadline_ns) {
    http_set_err(res, 5u, 0u);
    return 0;
  }
  return 1;
}

/* Polls FD for EVENTS until ready, deadline, signal or IO error.
   Returns 1 with *REVENTS_OUT set when FD has events, 0 with RES set otherwise. */
static int http_poll_fd(RunState *r, int fd, short events, uint64_t deadline_ns,
                        short *revents_out, HttpResult *res) {
  for (;;) {
    struct pollfd pfds[2];
    nfds_t nfds = 1u;
    uint64_t now_ns = 0u;
    uint64_t wait_deadline = deadline_ns;
    int timeout_ms;
    int pr;

    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      res->kind = HTTP_RES_INTERRUPTED;
      return 0;
    }
    if (!run_monotonic_ns(&now_ns)) {
      res->kind = HTTP_RES_CLOCK_FAIL;
      res->clock_msg = "CLOCK_MONOTONIC failed in httpRequest";
      return 0;
    }
    if (run_handler_expired(r, now_ns)) {
      res->kind = HTTP_RES_INTERRUPTED;
      return 0;
    }
    if (now_ns >= deadline_ns) {
      http_set_err(res, 5u, 0u);
      return 0;
    }
    if (r->phase == RUN_HANDLER && r->phase_deadline_ns < wait_deadline)
      wait_deadline = r->phase_deadline_ns;
    timeout_ms = poll_timeout_from_deadline(now_ns, wait_deadline, (uint64_t)INT_MAX);

    pfds[0].fd = fd;
    pfds[0].events = events;
    pfds[0].revents = 0;
    if (r->wake_pipe[0] >= 0) {
      pfds[1].fd = r->wake_pipe[0];
      pfds[1].events = POLLIN;
      pfds[1].revents = 0;
      nfds = 2u;
    }
    pr = sh_poll(pfds, nfds, timeout_ms);
    if (pr > 0 && nfds == 2u && (pfds[1].revents & POLLIN))
      run_drain_wake_pipe(r);
    if (run_sig_pending(r)) {
      run_drain_wake_pipe(r);
      res->kind = HTTP_RES_INTERRUPTED;
      return 0;
    }
    if (!run_monotonic_ns(&now_ns)) {
      res->kind = HTTP_RES_CLOCK_FAIL;
      res->clock_msg = "CLOCK_MONOTONIC failed in httpRequest";
      return 0;
    }
    if (run_handler_expired(r, now_ns)) {
      res->kind = HTTP_RES_INTERRUPTED;
      return 0;
    }
    if (pr < 0) {
      int e = errno_or_eio();
      if (e == EINTR)
        continue;
      http_set_io_errno(res, e);
      return 0;
    }
    if (pr > 0 && pfds[0].revents != 0) {
      if (pfds[0].revents & POLLNVAL) {
        http_set_io_errno(res, EBADF);
        return 0;
      }
      *revents_out = pfds[0].revents;
      return 1;
    }
    if (now_ns >= deadline_ns) {
      http_set_err(res, 5u, 0u);
      return 0;
    }
  }
}

/* Resolves HOST:PORT and establishes a non-blocking TCP connection.
   Returns 1 with *SOCK_OUT >= 0 on success, 0 with RES set on failure. */
static int http_connect_all(RunState *r, const char *host, uint16_t port,
                            uint64_t deadline_ns, int *sock_out, HttpResult *res) {
  struct addrinfo hints;
  struct addrinfo *ai_list = NULL;
  struct addrinfo *ai;
  char port_buf[8];
  int gai;
  int sock_fd = -1;
  int last_err = 0;

  *sock_out = -1;
  if (!http_check_state(r, deadline_ns, res))
    return 0;

  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  snprintf(port_buf, sizeof port_buf, "%u", (unsigned)port);

  gai = sh_getaddrinfo(host, port_buf, &hints, &ai_list);
  /* Signal and deadline checks come right after sh_getaddrinfo (sections 2.6, 4.5). */
  if (!http_check_state(r, deadline_ns, res)) {
    if (gai == 0 && ai_list != NULL)
      freeaddrinfo(ai_list);
    return 0;
  }
  if (gai != 0 || ai_list == NULL) {
    if (gai == 0 && ai_list != NULL)
      freeaddrinfo(ai_list);
    http_set_err(res, 1u, 0u);
    return 0;
  }

  for (ai = ai_list; ai != NULL; ai = ai->ai_next) {
    int s;
    int fl;
    int cr;
    int err = 0;

    if (!http_check_state(r, deadline_ns, res))
      break;

    s = sh_socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (s < 0) {
      int e = errno_or_eio();
      if (e == EAFNOSUPPORT || e == EPROTONOSUPPORT) {
        last_err = e;
        continue;
      }
      http_set_io_errno(res, e);
      break;
    }

    fl = sh_fcntl(s, F_GETFD, 0);
    if (fl < 0 || sh_fcntl(s, F_SETFD, fl | FD_CLOEXEC) < 0) {
      int e = errno_or_eio();
      (void)sh_close(s);
      http_set_io_errno(res, e);
      break;
    }
    fl = sh_fcntl(s, F_GETFL, 0);
    if (fl < 0 || sh_fcntl(s, F_SETFL, fl | O_NONBLOCK) < 0) {
      int e = errno_or_eio();
      (void)sh_close(s);
      http_set_io_errno(res, e);
      break;
    }

    cr = sh_connect(s, ai->ai_addr, ai->ai_addrlen);
    if (cr == 0) {
      sock_fd = s;
      break;
    }
    err = errno_or_eio();
    if (err == EINPROGRESS || err == EINTR) {
      short revents = 0;
      int so_err = 0;
      socklen_t so_len = (socklen_t)sizeof so_err;
      if (!http_poll_fd(r, s, POLLOUT, deadline_ns, &revents, res)) {
        (void)sh_close(s);
        break;
      }
      if (sh_getsockopt(s, SOL_SOCKET, SO_ERROR, &so_err, &so_len) < 0) {
        int e = errno_or_eio();
        (void)sh_close(s);
        http_set_io_errno(res, e);
        break;
      }
      if (so_err == 0) {
        sock_fd = s;
        break;
      }
      err = so_err;
    }

    (void)sh_close(s);
    if (http_is_connect_err(err) || err == ETIMEDOUT) {
      last_err = err;
      continue;
    }
    http_set_io_errno(res, err);
    break;
  }

  freeaddrinfo(ai_list);
  if (sock_fd >= 0) {
    *sock_out = sock_fd;
    return 1;
  }
  if (res->kind == HTTP_RES_OK) {
    if (last_err == ETIMEDOUT)
      http_set_err(res, 5u, 0u);
    else if (http_is_connect_err(last_err))
      http_set_err(res, 2u, 0u);
    else if (last_err != 0)
      http_set_io_errno(res, last_err);
    else
      http_set_err(res, 1u, 0u);
  }
  return 0;
}

typedef struct {
  RunState *r;
  int fd;
  int tls;
  br_ssl_engine_context *eng;
  int last_io_errno;
} HttpConn;

/* Maps BearSSL engine error codes per design section 6.7. */
static void http_map_bearssl_err(const HttpConn *conn, int berr, HttpResult *res) {
  if (berr == BR_ERR_IO) {
    http_set_io_errno(res, conn->last_io_errno != 0 ? conn->last_io_errno : EIO);
  } else if (berr >= 32 && berr <= 62) {
    http_set_err(res, 4u, (uint32_t)berr);
  } else {
    http_set_err(res, 3u, (uint32_t)berr);
  }
}

/* Initializes the BearSSL client profile, injects 32 bytes of entropy from
   /dev/urandom and sets the X.509 validation clock from CLOCK_REALTIME. */
static int http_tls_start(HttpConn *conn, const char *host, size_t anchor_count,
                          HttpResult *res) {
  unsigned char seed[32];
  size_t got = 0u;
  int ufd;
  int uerr = 0;
  struct timespec rt;
  int64_t sec;
  int64_t days64;
  int64_t rem64;

  br_ssl_client_init_full(&http_tls_client, &http_tls_x509,
                          http_trust_table, anchor_count);
  br_ssl_engine_set_buffer(&http_tls_client.eng, http_tls_iobuf,
                           sizeof http_tls_iobuf, 1);

  ufd = trust_open("/dev/urandom", &uerr);
  if (ufd < 0) {
    http_set_io_errno(res, uerr);
    return 0;
  }
  while (got < sizeof seed) {
    ssize_t n = sh_read(ufd, seed + got, sizeof seed - got);
    if (n > 0) {
      got += (size_t)n;
    } else if (n == 0) {
      (void)sh_close(ufd);
      http_set_io_errno(res, EIO);
      return 0;
    } else if (errno != EINTR) {
      int e = errno_or_eio();
      (void)sh_close(ufd);
      http_set_io_errno(res, e);
      return 0;
    }
  }
  (void)sh_close(ufd);
  br_ssl_engine_inject_entropy(&http_tls_client.eng, seed, sizeof seed);

  if (sh_clock_gettime(CLOCK_REALTIME, &rt) != 0) {
    res->kind = HTTP_RES_CLOCK_FAIL;
    res->clock_msg = "CLOCK_REALTIME failed in httpRequest";
    return 0;
  }
  sec = (int64_t)rt.tv_sec;
  days64 = sec / 86400;
  rem64 = sec % 86400;
  if (rem64 < 0) {
    rem64 += 86400;
    days64 -= 1;
  }
  days64 += 719528;
  if (days64 < 0 || days64 > (int64_t)UINT32_MAX) {
    res->kind = HTTP_RES_CLOCK_FAIL;
    res->clock_msg = "CLOCK_REALTIME out of range in httpRequest";
    return 0;
  }
  br_x509_minimal_set_time(&http_tls_x509, (uint32_t)days64, (uint32_t)rem64);

  conn->eng = &http_tls_client.eng;
  if (!br_ssl_client_reset(&http_tls_client, host, 0)) {
    http_map_bearssl_err(conn, br_ssl_engine_last_error(conn->eng), res);
    return 0;
  }
  return 1;
}

/* Drives the BearSSL low-level engine until WANT_MASK is set (or SENDREC is
   drained when WANT_MASK is 0). Returns 1 when ready, 0 on clean TLS
   close_notify (BR_SSL_CLOSED with error 0), -1 with RES set on fault. */
static int http_tls_pump(HttpConn *conn, unsigned want_mask,
                         uint64_t deadline_ns, HttpResult *res) {
  br_ssl_engine_context *eng = conn->eng;
  for (;;) {
    unsigned st = br_ssl_engine_current_state(eng);
    int need_pollout = 0;
    int need_pollin = 0;
    short ev = 0;
    short revents = 0;

    if (st == BR_SSL_CLOSED) {
      int berr = br_ssl_engine_last_error(eng);
      if (berr != 0) {
        http_map_bearssl_err(conn, berr, res);
        return -1;
      }
      return 0;
    }
    if (want_mask != 0u && (st & want_mask) != 0u)
      return 1;
    if (want_mask == 0u && (st & BR_SSL_SENDREC) == 0u)
      return 1;

    if (!http_check_state(conn->r, deadline_ns, res))
      return -1;

    if (st & BR_SSL_SENDREC) {
      size_t slen = 0u;
      unsigned char *sbuf = br_ssl_engine_sendrec_buf(eng, &slen);
      ssize_t w = sh_send(conn->fd, sbuf, slen, 0);
      if (w > 0) {
        br_ssl_engine_sendrec_ack(eng, (size_t)w);
        continue;
      }
      if (w == 0) {
        conn->last_io_errno = EIO;
        http_set_io_errno(res, EIO);
        return -1;
      }
      {
        int e = errno_or_eio();
        if (e == EINTR)
          continue;
        if (e == EAGAIN || e == EWOULDBLOCK) {
          need_pollout = 1;
        } else {
          conn->last_io_errno = e;
          http_set_io_errno(res, e);
          return -1;
        }
      }
    }

    if (st & BR_SSL_RECVREC) {
      size_t rlen = 0u;
      unsigned char *rbuf = br_ssl_engine_recvrec_buf(eng, &rlen);
      ssize_t nr = sh_recv(conn->fd, rbuf, rlen, 0);
      if (nr > 0) {
        br_ssl_engine_recvrec_ack(eng, (size_t)nr);
        continue;
      }
      if (nr == 0) {
        /* TCP EOF before BearSSL saw close_notify (section 6.7). */
        http_set_err(res, 6u, 0u);
        return -1;
      }
      {
        int e = errno_or_eio();
        if (e == EINTR)
          continue;
        if (e == EAGAIN || e == EWOULDBLOCK) {
          need_pollin = 1;
        } else {
          conn->last_io_errno = e;
          http_set_io_errno(res, e);
          return -1;
        }
      }
    }

    if (need_pollout)
      ev |= POLLOUT;
    if (need_pollin)
      ev |= POLLIN;
    if (ev == 0) {
      int berr = br_ssl_engine_last_error(eng);
      if (berr != 0)
        http_map_bearssl_err(conn, berr, res);
      else
        http_set_err(res, 6u, 0u);
      return -1;
    }
    if (!http_poll_fd(conn->r, conn->fd, ev, deadline_ns, &revents, res))
      return -1;
  }
}

static int http_conn_send_all(HttpConn *conn, const unsigned char *data, size_t len,
                              uint64_t deadline_ns, HttpResult *res) {
  size_t off = 0u;
  if (conn->tls) {
    while (off < len) {
      int rc = http_tls_pump(conn, BR_SSL_SENDAPP, deadline_ns, res);
      size_t avail = 0u;
      unsigned char *dst;
      size_t take;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (rc < 0)
        return 0;
      dst = br_ssl_engine_sendapp_buf(conn->eng, &avail);
      take = len - off;
      if (take > avail)
        take = avail;
      memcpy(dst, data + off, take);
      br_ssl_engine_sendapp_ack(conn->eng, take);
      off += take;
    }
    return 1;
  }

  while (off < len) {
    ssize_t w;
    if (!http_check_state(conn->r, deadline_ns, res))
      return 0;
    w = sh_send(conn->fd, data + off, len - off, 0);
    if (w > 0) {
      off += (size_t)w;
    } else if (w == 0) {
      http_set_io_errno(res, EIO);
      return 0;
    } else {
      int e = errno_or_eio();
      if (e == EINTR)
        continue;
      if (e == EAGAIN || e == EWOULDBLOCK) {
        short revents = 0;
        if (!http_poll_fd(conn->r, conn->fd, POLLOUT, deadline_ns, &revents, res))
          return 0;
        continue;
      }
      http_set_io_errno(res, e);
      return 0;
    }
  }
  return 1;
}

static int http_conn_flush(HttpConn *conn, uint64_t deadline_ns, HttpResult *res) {
  int rc;
  if (!conn->tls)
    return 1;
  br_ssl_engine_flush(conn->eng, 0);
  rc = http_tls_pump(conn, 0u, deadline_ns, res);
  if (rc == 0) {
    http_set_err(res, 6u, 0u);
    return 0;
  }
  return rc > 0;
}

/* Reads up to CAP plaintext bytes into BUF. Returns >0 on data, 0 on clean EOF
   (TCP EOF for plain HTTP, TLS close_notify for HTTPS), -1 with RES set on fault. */
static ssize_t http_conn_recv(HttpConn *conn, unsigned char *buf, size_t cap,
                              uint64_t deadline_ns, HttpResult *res) {
  if (conn->tls) {
    int rc = http_tls_pump(conn, BR_SSL_RECVAPP, deadline_ns, res);
    size_t avail = 0u;
    unsigned char *src;
    size_t take;
    if (rc <= 0)
      return (ssize_t)rc;
    src = br_ssl_engine_recvapp_buf(conn->eng, &avail);
    take = avail < cap ? avail : cap;
    memcpy(buf, src, take);
    br_ssl_engine_recvapp_ack(conn->eng, take);
    return (ssize_t)take;
  }

  for (;;) {
    ssize_t n;
    if (!http_check_state(conn->r, deadline_ns, res))
      return -1;
    n = sh_recv(conn->fd, buf, cap, 0);
    if (n >= 0)
      return n;
    {
      int e = errno_or_eio();
      if (e == EINTR)
        continue;
      if (e == EAGAIN || e == EWOULDBLOCK) {
        short revents = 0;
        if (!http_poll_fd(conn->r, conn->fd, POLLIN, deadline_ns, &revents, res))
          return -1;
        continue;
      }
      http_set_io_errno(res, e);
      return -1;
    }
  }
}

/* Request head assembly into run_io_scratch (design section 2.6). */
static int http_buf_append(unsigned char *out, size_t cap, size_t *len,
                           const void *src, size_t n) {
  if (n > cap - *len)
    return 0;
  if (n > 0u)
    memcpy(out + *len, src, n);
  *len += n;
  return 1;
}

static int http_build_request_head(const unsigned char *req_bytes, size_t req_len,
                                   const ScriptHttpReqView *view, size_t body_len,
                                   unsigned char *out, size_t out_cap,
                                   size_t *out_len) {
  size_t len = 0u;
  int default_port = (view->scheme == 0u && view->port == 80u) ||
                     (view->scheme == 1u && view->port == 443u);
  int need_cl = (body_len > 0u) ||
                (view->method.len == 4u && memcmp(view->method.ptr, "POST", 4u) == 0) ||
                (view->method.len == 3u && memcmp(view->method.ptr, "PUT", 3u) == 0) ||
                (view->method.len == 5u && memcmp(view->method.ptr, "PATCH", 5u) == 0);
  size_t hpos = view->headers_off;
  uint32_t i;

  if (!http_buf_append(out, out_cap, &len, view->method.ptr, view->method.len) ||
      !http_buf_append(out, out_cap, &len, " ", 1u) ||
      !http_buf_append(out, out_cap, &len, view->target.ptr, view->target.len) ||
      !http_buf_append(out, out_cap, &len, " HTTP/1.1\r\nHost: ", 17u) ||
      !http_buf_append(out, out_cap, &len, view->host.ptr, view->host.len))
    return 0;
  if (!default_port) {
    char pbuf[8];
    int pn = snprintf(pbuf, sizeof pbuf, ":%u", (unsigned)view->port);
    if (pn <= 0 || !http_buf_append(out, out_cap, &len, pbuf, (size_t)pn))
      return 0;
  }
  if (!http_buf_append(out, out_cap, &len, "\r\nConnection: close\r\n", 21u))
    return 0;
  if (need_cl) {
    char clbuf[48];
    int cn = snprintf(clbuf, sizeof clbuf, "Content-Length: %llu\r\n",
                      (unsigned long long)body_len);
    if (cn <= 0 || !http_buf_append(out, out_cap, &len, clbuf, (size_t)cn))
      return 0;
  }
  for (i = 0u; i < view->header_count; i++) {
    ScriptBytes name;
    ScriptBytes val;
    if (!script_http_req_next_header(req_bytes, req_len, &hpos, &name, &val))
      return 0;
    if (!http_buf_append(out, out_cap, &len, name.ptr, name.len) ||
        !http_buf_append(out, out_cap, &len, ": ", 2u) ||
        !http_buf_append(out, out_cap, &len, val.ptr, val.len) ||
        !http_buf_append(out, out_cap, &len, "\r\n", 2u))
      return 0;
  }
  if (!http_buf_append(out, out_cap, &len, "\r\n", 2u))
    return 0;
  *out_len = len;
  return 1;
}

/* Buffered response reader backed by run_io_scratch. */
typedef struct {
  HttpConn *conn;
  unsigned char *buf;
  size_t cap;
  size_t pos;
  size_t end;
  int eof;
} HttpReader;

static int http_reader_refill(HttpReader *rd, uint64_t deadline_ns, HttpResult *res) {
  ssize_t n;
  if (rd->eof)
    return 0;
  rd->pos = 0u;
  rd->end = 0u;
  n = http_conn_recv(rd->conn, rd->buf, rd->cap, deadline_ns, res);
  if (n > 0) {
    rd->end = (size_t)n;
    return 1;
  }
  if (n == 0) {
    rd->eof = 1;
    return 0;
  }
  return -1;
}

static int http_reader_get_byte(HttpReader *rd, unsigned char *out_b,
                                uint64_t deadline_ns, HttpResult *res) {
  if (rd->pos >= rd->end) {
    int rc = http_reader_refill(rd, deadline_ns, res);
    if (rc <= 0)
      return rc;
  }
  *out_b = rd->buf[rd->pos++];
  return 1;
}

static ssize_t http_reader_take(HttpReader *rd, unsigned char *dst, size_t max_len,
                                uint64_t deadline_ns, HttpResult *res) {
  size_t avail;
  size_t take;
  if (rd->pos >= rd->end) {
    int rc = http_reader_refill(rd, deadline_ns, res);
    if (rc <= 0)
      return (ssize_t)rc;
  }
  avail = rd->end - rd->pos;
  take = avail < max_len ? avail : max_len;
  if (dst != NULL && take > 0u)
    memcpy(dst, rd->buf + rd->pos, take);
  rd->pos += take;
  return (ssize_t)take;
}

static unsigned char http_ascii_lower(unsigned char c) {
  if (c >= 'A' && c <= 'Z')
    return (unsigned char)(c + ('a' - 'A'));
  return c;
}

static int http_eq_ci(const unsigned char *p, size_t len, const char *lit) {
  size_t i = 0u;
  while (lit[i] != '\0') {
    if (i >= len || http_ascii_lower(p[i]) != (unsigned char)lit[i])
      return 0;
    i++;
  }
  return i == len;
}

static int http_tchar(unsigned char c) {
  unsigned char lc = http_ascii_lower(c);
  if ((lc >= 'a' && lc <= 'z') || (lc >= '0' && lc <= '9'))
    return 1;
  switch (lc) {
  case '!': case '#': case '$': case '%': case '&': case '\'': case '*':
  case '+': case '-': case '.': case '^': case '_': case '`': case '|': case '~':
    return 1;
  default:
    return 0;
  }
}

static int http_field_char(unsigned char c) {
  return c == '\t' || (c >= 0x20u && c != 0x7Fu);
}

static int http_emit_head_byte(int is_interim, size_t *dropped_bytes,
                               unsigned char *region, size_t cap_sz,
                               size_t *resp_len, unsigned char b,
                               HttpResult *res) {
  if (is_interim) {
    if (*dropped_bytes >= RUN_IO_SCRATCH_BYTES) {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    (*dropped_bytes)++;
    return 1;
  }
  if (*resp_len >= cap_sz) {
    res->kind = HTTP_RES_OVER;
    return 0;
  }
  region[(*resp_len)++] = b;
  return 1;
}

/* Reads and validates response heads, dropping up to 4 interim 1xx heads and
   writing the final head straight into REGION[0, *RESP_LEN_OUT). */
static int http_read_final_head(HttpReader *rd, unsigned char *region, size_t cap_sz,
                                uint64_t deadline_ns, size_t *resp_len_out,
                                ScriptHttpRespView *resp_view_out,
                                HttpResult *res) {
  static const unsigned char HTTP_PREFIX[7] = { 'H', 'T', 'T', 'P', '/', '1', '.' };
  uint32_t interim_count = 0u;
  size_t dropped_bytes = 0u;

  for (;;) {
    unsigned char prefix[12];
    size_t i;
    uint16_t status;
    int is_interim;
    size_t resp_len = 0u;
    unsigned char c = 0u;
    int rc;

    for (i = 0u; i < 12u; i++) {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (i < 7u) {
        if (c != HTTP_PREFIX[i]) {
          http_set_err(res, 7u, 0u);
          return 0;
        }
      } else if (i == 7u) {
        if (c != '0' && c != '1') {
          http_set_err(res, 7u, 0u);
          return 0;
        }
      } else if (i == 8u) {
        if (c != ' ') {
          http_set_err(res, 7u, 0u);
          return 0;
        }
      } else if (i == 9u) {
        if (c < '1' || c > '5') {
          http_set_err(res, 7u, 0u);
          return 0;
        }
      } else {
        if (c < '0' || c > '9') {
          http_set_err(res, 7u, 0u);
          return 0;
        }
      }
      prefix[i] = c;
    }

    status = (uint16_t)((prefix[9u] - '0') * 100u +
                        (prefix[10u] - '0') * 10u +
                        (prefix[11u] - '0'));
    is_interim = (status < 200u);
    if (is_interim) {
      if (interim_count >= 4u) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      interim_count++;
    }

    /* Validate byte 12 before cap check so "HTTP/1.1 200X" is httpBadResponse. */
    rc = http_reader_get_byte(rd, &c, deadline_ns, res);
    if (rc < 0)
      return 0;
    if (rc == 0) {
      http_set_err(res, 6u, 0u);
      return 0;
    }
    if (c != ' ' && c != '\r') {
      http_set_err(res, 7u, 0u);
      return 0;
    }

    for (i = 0u; i < 12u; i++) {
      if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                               &resp_len, prefix[i], res))
        return 0;
    }
    if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                             &resp_len, c, res))
      return 0;

    if (c == ' ') {
      for (;;) {
        rc = http_reader_get_byte(rd, &c, deadline_ns, res);
        if (rc < 0)
          return 0;
        if (rc == 0) {
          http_set_err(res, 6u, 0u);
          return 0;
        }
        if (c == '\r') {
          if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                   &resp_len, c, res))
            return 0;
          break;
        }
        if (!http_field_char(c)) {
          http_set_err(res, 7u, 0u);
          return 0;
        }
        if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                 &resp_len, c, res))
          return 0;
      }
    }

    rc = http_reader_get_byte(rd, &c, deadline_ns, res);
    if (rc < 0)
      return 0;
    if (rc == 0) {
      http_set_err(res, 6u, 0u);
      return 0;
    }
    if (c != '\n') {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                             &resp_len, c, res))
      return 0;

    /* Header lines through terminating empty CRLF. */
    for (;;) {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (c == '\r') {
        if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                 &resp_len, c, res))
          return 0;
        rc = http_reader_get_byte(rd, &c, deadline_ns, res);
        if (rc < 0)
          return 0;
        if (rc == 0) {
          http_set_err(res, 6u, 0u);
          return 0;
        }
        if (c != '\n') {
          http_set_err(res, 7u, 0u);
          return 0;
        }
        if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                 &resp_len, c, res))
          return 0;
        break;
      }

      if (!http_tchar(c)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                               &resp_len, c, res))
        return 0;
      for (;;) {
        rc = http_reader_get_byte(rd, &c, deadline_ns, res);
        if (rc < 0)
          return 0;
        if (rc == 0) {
          http_set_err(res, 6u, 0u);
          return 0;
        }
        if (c == ':') {
          if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                   &resp_len, c, res))
            return 0;
          break;
        }
        if (!http_tchar(c)) {
          http_set_err(res, 7u, 0u);
          return 0;
        }
        if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                 &resp_len, c, res))
          return 0;
      }
      for (;;) {
        rc = http_reader_get_byte(rd, &c, deadline_ns, res);
        if (rc < 0)
          return 0;
        if (rc == 0) {
          http_set_err(res, 6u, 0u);
          return 0;
        }
        if (c == '\r') {
          if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                   &resp_len, c, res))
            return 0;
          break;
        }
        if (!http_field_char(c)) {
          http_set_err(res, 7u, 0u);
          return 0;
        }
        if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                                 &resp_len, c, res))
          return 0;
      }
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (c != '\n') {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      if (!http_emit_head_byte(is_interim, &dropped_bytes, region, cap_sz,
                               &resp_len, c, res))
        return 0;
    }

    if (is_interim)
      continue;

    if (!script_http_resp_parse(region, resp_len, resp_view_out) ||
        resp_view_out->head_len != resp_len) {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    *resp_len_out = resp_len;
    return 1;
  }
}

static int http_parse_u64_dec(const unsigned char *p, size_t len, uint64_t *out) {
  uint64_t v = 0u;
  size_t i;
  if (len == 0u)
    return 0;
  for (i = 0u; i < len; i++) {
    uint64_t d;
    if (p[i] < '0' || p[i] > '9')
      return 0;
    d = (uint64_t)(p[i] - '0');
    if (v > (UINT64_MAX - d) / 10u)
      return 0;
    v = v * 10u + d;
  }
  *out = v;
  return 1;
}

static int http_read_fixed_bytes(HttpReader *rd, uint64_t rem,
                                 unsigned char *region, size_t cap_sz,
                                 size_t *resp_len, uint64_t deadline_ns,
                                 HttpResult *res) {
  while (rem > 0u) {
    size_t space = cap_sz - *resp_len;
    if (space == 0u) {
      unsigned char extra = 0u;
      int rc = http_reader_get_byte(rd, &extra, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      res->kind = HTTP_RES_OVER;
      return 0;
    }
    {
      size_t want = rem < (uint64_t)space ? (size_t)rem : space;
      ssize_t got = http_reader_take(rd, region + *resp_len, want, deadline_ns, res);
      if (got < 0)
        return 0;
      if (got == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      *resp_len += (size_t)got;
      rem -= (uint64_t)got;
    }
  }
  return 1;
}

static int http_read_crlf(HttpReader *rd, uint64_t deadline_ns, HttpResult *res) {
  unsigned char b = 0u;
  int rc = http_reader_get_byte(rd, &b, deadline_ns, res);
  if (rc < 0)
    return 0;
  if (rc == 0) {
    http_set_err(res, 6u, 0u);
    return 0;
  }
  if (b != '\r') {
    http_set_err(res, 7u, 0u);
    return 0;
  }
  rc = http_reader_get_byte(rd, &b, deadline_ns, res);
  if (rc < 0)
    return 0;
  if (rc == 0) {
    http_set_err(res, 6u, 0u);
    return 0;
  }
  if (b != '\n') {
    http_set_err(res, 7u, 0u);
    return 0;
  }
  return 1;
}

static int http_read_chunk_size(HttpReader *rd, uint64_t *size_out,
                                uint64_t deadline_ns, HttpResult *res) {
  uint64_t sz = 0u;
  size_t digits = 0u;
  size_t line_bytes = 0u;
  int in_ext = 0;
  int saw_ws = 0;
  unsigned char c = 0u;

  for (;;) {
    int rc = http_reader_get_byte(rd, &c, deadline_ns, res);
    if (rc < 0)
      return 0;
    if (rc == 0) {
      http_set_err(res, 6u, 0u);
      return 0;
    }
    if (line_bytes >= 8192u) {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    line_bytes++;
    if (c == '\r') {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (c != '\n' || digits == 0u || (saw_ws && !in_ext)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      *size_out = sz;
      return 1;
    }
    if (!in_ext) {
      if (!saw_ws &&
          ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
        uint64_t d;
        if (c >= '0' && c <= '9')
          d = (uint64_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
          d = (uint64_t)(10 + (c - 'a'));
        else
          d = (uint64_t)(10 + (c - 'A'));
        if (sz > (UINT64_MAX - d) / 16u) {
          http_set_err(res, 7u, 0u);
          return 0;
        }
        sz = sz * 16u + d;
        digits++;
      } else if (digits > 0u && (c == ' ' || c == '\t')) {
        saw_ws = 1;
      } else if (digits > 0u && c == ';') {
        in_ext = 1;
      } else {
        http_set_err(res, 7u, 0u);
        return 0;
      }
    } else {
      if (!http_field_char(c)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
    }
  }
}

static int http_read_chunked_body(HttpReader *rd, unsigned char *region, size_t cap_sz,
                                  size_t *resp_len, uint64_t deadline_ns,
                                  HttpResult *res) {
  size_t trailer_bytes = 0u;
  for (;;) {
    uint64_t chunk_sz = 0u;
    if (!http_read_chunk_size(rd, &chunk_sz, deadline_ns, res))
      return 0;
    if (chunk_sz == 0u)
      break;
    if (!http_read_fixed_bytes(rd, chunk_sz, region, cap_sz, resp_len, deadline_ns, res))
      return 0;
    if (!http_read_crlf(rd, deadline_ns, res))
      return 0;
  }

  /* Trailer section through terminating empty CRLF. */
  for (;;) {
    unsigned char c = 0u;
    int rc = http_reader_get_byte(rd, &c, deadline_ns, res);
    if (rc < 0)
      return 0;
    if (rc == 0) {
      http_set_err(res, 6u, 0u);
      return 0;
    }
    if (c == '\r') {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (c != '\n') {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      return 1;
    }
    if (!http_tchar(c)) {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    if (++trailer_bytes > RUN_IO_SCRATCH_BYTES) {
      http_set_err(res, 7u, 0u);
      return 0;
    }
    for (;;) {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (++trailer_bytes > RUN_IO_SCRATCH_BYTES) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      if (c == ':')
        break;
      if (!http_tchar(c)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
    }
    for (;;) {
      rc = http_reader_get_byte(rd, &c, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0) {
        http_set_err(res, 6u, 0u);
        return 0;
      }
      if (++trailer_bytes > RUN_IO_SCRATCH_BYTES) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      if (c == '\r')
        break;
      if (!http_field_char(c)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
    }
    rc = http_reader_get_byte(rd, &c, deadline_ns, res);
    if (rc < 0)
      return 0;
    if (rc == 0) {
      http_set_err(res, 6u, 0u);
      return 0;
    }
    if (c != '\n') {
      http_set_err(res, 7u, 0u);
      return 0;
    }
  }
}

static int http_read_eof_body(HttpReader *rd, unsigned char *region, size_t cap_sz,
                              size_t *resp_len, uint64_t deadline_ns,
                              HttpResult *res) {
  for (;;) {
    size_t space = cap_sz - *resp_len;
    if (space == 0u) {
      unsigned char extra = 0u;
      int rc = http_reader_get_byte(rd, &extra, deadline_ns, res);
      if (rc < 0)
        return 0;
      if (rc == 0)
        return 1;
      res->kind = HTTP_RES_OVER;
      return 0;
    }
    {
      ssize_t got = http_reader_take(rd, region + *resp_len, space, deadline_ns, res);
      if (got < 0)
        return 0;
      if (got == 0)
        return 1;
      *resp_len += (size_t)got;
    }
  }
}

static int http_read_body(HttpReader *rd, const ScriptHttpReqView *req_view,
                          const ScriptHttpRespView *resp_view,
                          unsigned char *region, size_t cap_sz, size_t *resp_len,
                          uint64_t deadline_ns, HttpResult *res) {
  size_t hpos = resp_view->headers_off;
  ScriptBytes hname;
  ScriptBytes hval;
  int has_te = 0;
  int has_cl = 0;
  uint64_t cl_val = 0u;
  int no_body;

  while (script_http_resp_next_header(region, resp_view, &hpos, &hname, &hval)) {
    if (http_eq_ci(hname.ptr, hname.len, "transfer-encoding")) {
      if (has_te || !http_eq_ci(hval.ptr, hval.len, "chunked")) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      has_te = 1;
    } else if (http_eq_ci(hname.ptr, hname.len, "content-length")) {
      uint64_t v = 0u;
      if (!http_parse_u64_dec(hval.ptr, hval.len, &v)) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      if (has_cl && v != cl_val) {
        http_set_err(res, 7u, 0u);
        return 0;
      }
      has_cl = 1;
      cl_val = v;
    }
  }
  if (has_te && has_cl) {
    http_set_err(res, 7u, 0u);
    return 0;
  }

  no_body = (req_view->method.len == 4u && memcmp(req_view->method.ptr, "HEAD", 4u) == 0) ||
            resp_view->status == 204u || resp_view->status == 304u;
  if (no_body)
    return 1;
  if (has_te)
    return http_read_chunked_body(rd, region, cap_sz, resp_len, deadline_ns, res);
  if (has_cl)
    return http_read_fixed_bytes(rd, cl_val, region, cap_sz, resp_len, deadline_ns, res);
  return http_read_eof_body(rd, region, cap_sz, resp_len, deadline_ns, res);
}

const Value *run_cmd_http_request(RunState *r, const Value *req_val,
                                  const Value *body_val, const Value *anchors_val) {
  Machine *m = r->m;
  const Value *req_bytes = req_val->args[0];
  const Value *anchor_bytes = anchors_val->args[0];
  ScriptHttpReqView view;
  ScriptHttpRespView resp_view;
  unsigned char *region = NULL;
  unsigned char *committed = NULL;
  size_t cap_sz = 0u;
  size_t anchor_count = 0u;
  uint64_t now_ns = 0u;
  uint64_t deadline_ns = 0u;
  char host_buf[HTTP_HOST_MAX_BYTES + 1u];
  HttpConn conn;
  HttpReader rd;
  HttpResult res;
  size_t req_head_len = 0u;
  size_t resp_len = 0u;

  if (!script_http_req_parse(req_bytes->bytes, req_bytes->byte_len, &view)) {
    run_fail(r, CODE_RUN_STUCK, 125, "httpRequest request is not canonical");
    return NULL;
  }
  if (view.scheme == 1u &&
      !script_trust_decode_anchors(anchor_bytes->bytes, anchor_bytes->byte_len,
                                   http_trust_table, http_trust_scratch,
                                   &anchor_count)) {
    run_fail(r, CODE_RUN_STUCK, 125, "httpRequest anchors are not canonical");
    return NULL;
  }
  /* The ledger check comes before the first effect (section 5.3). */
  if (view.response_cap <= (uint64_t)SIZE_MAX) {
    cap_sz = (size_t)view.response_cap;
    region = world_begin(&r->world, cap_sz);
  }
  if (region == NULL) {
    run_count_command(r);
    run_grant(r);
    return http_fault(r, 0u, 0u);
  }

  memset(&res, 0, sizeof res);
  res.kind = HTTP_RES_OK;
  memset(&conn, 0, sizeof conn);
  conn.r = r;
  conn.fd = -1;
  conn.tls = (view.scheme == 1u);

  if (run_sig_pending(r)) {
    run_drain_wake_pipe(r);
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  if (!run_monotonic_ns(&now_ns)) {
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125, "CLOCK_MONOTONIC failed in httpRequest");
    return NULL;
  }
  if (run_handler_expired(r, now_ns)) {
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  }
  if (view.timeout_nanos > UINT64_MAX - now_ns)
    deadline_ns = UINT64_MAX;
  else
    deadline_ns = now_ns + view.timeout_nanos;

  if (view.host.len > HTTP_HOST_MAX_BYTES) {
    world_abort(&r->world);
    run_fail(r, CODE_RUN_STUCK, 125, "httpRequest host exceeds limit");
    return NULL;
  }
  memcpy(host_buf, view.host.ptr, view.host.len);
  host_buf[view.host.len] = '\0';

  if (http_connect_all(r, host_buf, view.port, deadline_ns, &conn.fd, &res)) {
    int ready = 1;
    if (conn.tls)
      ready = http_tls_start(&conn, host_buf, anchor_count, &res);
    if (ready) {
      if (!http_build_request_head(req_bytes->bytes, req_bytes->byte_len, &view,
                                   body_val->byte_len, run_io_scratch,
                                   sizeof run_io_scratch, &req_head_len)) {
        http_set_err(&res, 8u, (uint32_t)EINVAL);
      } else if (http_conn_send_all(&conn, run_io_scratch, req_head_len,
                                    deadline_ns, &res) &&
                 (body_val->byte_len == 0u ||
                  http_conn_send_all(&conn, body_val->bytes, body_val->byte_len,
                                     deadline_ns, &res)) &&
                 http_conn_flush(&conn, deadline_ns, &res)) {
        memset(&rd, 0, sizeof rd);
        rd.conn = &conn;
        rd.buf = run_io_scratch;
        rd.cap = sizeof run_io_scratch;
        if (http_read_final_head(&rd, region, cap_sz, deadline_ns, &resp_len,
                                 &resp_view, &res)) {
          (void)http_read_body(&rd, &view, &resp_view, region, cap_sz, &resp_len,
                               deadline_ns, &res);
        }
      }
    }
  }

  if (conn.fd >= 0)
    (void)sh_close(conn.fd);

  switch (res.kind) {
  case HTTP_RES_INTERRUPTED:
    world_abort(&r->world);
    r->interrupted = 1;
    return NULL;
  case HTTP_RES_CLOCK_FAIL:
    world_abort(&r->world);
    run_fail(r, CODE_RUN_CLOCK, 125,
             res.clock_msg != NULL ? res.clock_msg : "clock failed in httpRequest");
    return NULL;
  case HTTP_RES_OVER:
    world_abort(&r->world);
    run_count_command(r);
    run_grant(r);
    return http_fault(r, 0u, 0u);
  case HTTP_RES_ERR:
    world_abort(&r->world);
    run_count_command(r);
    run_grant(r);
    return http_fault(r, res.err_code, res.err_num);
  case HTTP_RES_OK: {
    const Value *raw;
    const Value *hresp;
    const Value *coded;
    committed = world_commit(&r->world, resp_len);
    if (committed == NULL) {
      world_abort(&r->world);
      diag_fail(m->diag, "OOM", r->entry_name, "world commit failed");
      return NULL;
    }
    run_count_command(r);
    run_grant(r);
    raw = val_bytes(m, committed, resp_len);
    hresp = raw == NULL ? NULL : val_make(m, OP_HTTP_RESP_OF, 0, 1, raw, NULL, NULL);
    coded = hresp == NULL ? NULL : val_make(m, OP_INR, 0, 1, hresp, NULL, NULL);
    return coded == NULL ? NULL : run_decode(r, r->def_resp_http, coded);
  }
  }
  return NULL;
}
