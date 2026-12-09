/* The TLS library probe of slice S5 U2 (Q-S5-1 (a), Q-S5-4 (a), Q-S5-5 (a),
   Q-S5-7 (a)). Links vendored BearSSL 0.6 (portable C subset) and runs:
   1. Explicit trust anchor loading from PEM bytes (file or embedded default).
   2. A TLS 1.2 handshake between a BearSSL client and a BearSSL server in one
      process over memory buffers (no socket).
   3. A TLS 1.2 handshake between client and server in one process over a
      loopback TCP socket (127.0.0.1).
   4. Negative control 1: wrong trust anchor fails (BR_ERR_X509_NOT_TRUSTED).
   5. Negative control 2: wrong host name fails (BR_ERR_X509_BAD_SERVER_NAME).
   Exit 0: PROBE OK. Exit 1: a step failed. Exit 2: usage. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "bearssl.h"

/* Generated test PKI (EC P-256, valid 2026-12-08 to 2046-12-03). */
static const char TEST_CA_PEM_DEFAULT[] =
  "-----BEGIN CERTIFICATE-----\n"
  "MIIBdzCCARygAwIBAgIUMrU26j8cERbA4Rj59BhqXQh1hP8wCgYIKoZIzj0EAwIw\n"
  "GTEXMBUGA1UEAwwOZXJyYW5kLXRlc3QtY2EwHhcNMjYxMjA4MDU1MjQ0WhcNNDYx\n"
  "MjAzMDU1MjQ0WjAZMRcwFQYDVQQDDA5lcnJhbmQtdGVzdC1jYTBZMBMGByqGSM49\n"
  "AgEGCCqGSM49AwEHA0IABB6mtbwZkpdjv2jqDiPbJlyI7NQ8rzFtC25hnTTO10he\n"
  "B/dqiSrJkQePNfEwSl1rfIgicFoo4sWhVFnqazKxspSjQjBAMA8GA1UdEwEB/wQF\n"
  "MAMBAf8wDgYDVR0PAQH/BAQDAgEGMB0GA1UdDgQWBBRpVjNdsX9B/c6WbnOHdbW0\n"
  "dqSSxDAKBggqhkjOPQQDAgNJADBGAiEAhRy1umuKr8SrZQTuBg+kQdED9Dejq7Ol\n"
  "EzI/+DsVEScCIQD0Hvs9i7Nc83wUhyGQL6FrncoxESAA44CAWmBtoA4SyA==\n"
  "-----END CERTIFICATE-----\n";

static const char WRONG_CA_PEM[] =
  "-----BEGIN CERTIFICATE-----\n"
  "MIIBeTCCAR6gAwIBAgIUOc4uci0f734iosCoJtRlPUgMm/swCgYIKoZIzj0EAwIw\n"
  "GjEYMBYGA1UEAwwPZXJyYW5kLXdyb25nLWNhMB4XDTI2MTIwODA1NTI0NFoXDTQ2\n"
  "MTIwMzA1NTI0NFowGjEYMBYGA1UEAwwPZXJyYW5kLXdyb25nLWNhMFkwEwYHKoZI\n"
  "zj0CAQYIKoZIzj0DAQcDQgAEeVlqOV6usDmdCgPZO0AsqXyXy0URgj8fP+8yFMqL\n"
  "oFz4HOePTS6KpVhP4JMqBCz6VXoKDFVNPB9Jg286UwaSwKNCMEAwDwYDVR0TAQH/\n"
  "BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAQYwHQYDVR0OBBYEFLrrM/Jlp2LrVN2cKywg\n"
  "WCfwphxNMAoGCCqGSM49BAMCA0kAMEYCIQDnKD8n+vJJQATCjTAY/Sa/Z8jIRUS2\n"
  "gNGu/Rc28qJoZAIhAKn4VnqOm/KrT40XImQu4g74o15qRUolh4PO4KxVVxUM\n"
  "-----END CERTIFICATE-----\n";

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

typedef struct {
  unsigned char data[4096];
  size_t len;
  int overflow;
} DerBuf;

typedef struct {
  unsigned char dn[512];
  size_t dn_len;
  int dn_overflow;
  unsigned char pk_buf[512];
  br_x509_trust_anchor ta;
} TaStorage;

typedef struct {
  DerBuf cert_der;
  br_x509_certificate chain[1];
  unsigned char key_x[128];
  br_ec_private_key ec_key;
} ServerCred;

static int fail(const char *step, int rc) {
  printf("PROBE FAIL %s %d\n", step, rc);
  return 1;
}

static void der_append(void *ctx, const void *src, size_t len) {
  DerBuf *b = (DerBuf *)ctx;
  if (b->overflow || len > sizeof b->data - b->len) {
    b->overflow = 1;
    return;
  }
  memcpy(b->data + b->len, src, len);
  b->len += len;
}

static void dn_append(void *ctx, const void *src, size_t len) {
  TaStorage *ts = (TaStorage *)ctx;
  if (ts->dn_overflow || len > sizeof ts->dn - ts->dn_len) {
    ts->dn_overflow = 1;
    return;
  }
  memcpy(ts->dn + ts->dn_len, src, len);
  ts->dn_len += len;
}

/* Decodes one PEM object with the expected banner name into out. */
static int decode_pem_one(const char *pem, size_t pem_len,
                          const char *want_name, DerBuf *out) {
  br_pem_decoder_context pc;
  size_t off = 0;
  int in_obj = 0;
  int found = 0;

  memset(out, 0, sizeof *out);
  br_pem_decoder_init(&pc);
  while (off <= pem_len) {
    size_t pushed;
    int ev;
    if (off < pem_len) {
      pushed = br_pem_decoder_push(&pc, pem + off, pem_len - off);
      off += pushed;
    } else {
      /* Feed one trailing newline to flush a final line without '\n'. */
      static const unsigned char NL[1] = { '\n' };
      pushed = br_pem_decoder_push(&pc, NL, 1u);
      if (pushed == 0) {
        /* Drain pending event before advancing past sentinel. */
      } else {
        off++;
      }
    }
    ev = br_pem_decoder_event(&pc);
    if (ev == 0) {
      if (off > pem_len) break;
      continue;
    }
    if (ev == BR_PEM_BEGIN_OBJ) {
      if (found || strcmp(br_pem_decoder_name(&pc), want_name) != 0) {
        return -1;
      }
      in_obj = 1;
      br_pem_decoder_setdest(&pc, der_append, out);
    } else if (ev == BR_PEM_END_OBJ) {
      if (!in_obj || out->overflow || out->len == 0) {
        return -2;
      }
      in_obj = 0;
      found = 1;
    } else if (ev == BR_PEM_ERROR) {
      return -3;
    }
  }
  if (!found || in_obj || out->overflow || out->len == 0) {
    return -4;
  }
  return 0;
}

/* Parses a PEM certificate into a BearSSL trust anchor without malloc. */
static int load_ta_from_pem(const char *pem, size_t pem_len, TaStorage *ts) {
  DerBuf der;
  br_x509_decoder_context dc;
  const br_x509_pkey *pk;
  int rc;

  memset(ts, 0, sizeof *ts);
  rc = decode_pem_one(pem, pem_len, "CERTIFICATE", &der);
  if (rc != 0) return rc;

  br_x509_decoder_init(&dc, dn_append, ts);
  br_x509_decoder_push(&dc, der.data, der.len);
  rc = br_x509_decoder_last_error(&dc);
  if (rc != 0) return rc;
  if (ts->dn_overflow || ts->dn_len == 0) return -10;
  if (!br_x509_decoder_isCA(&dc)) return -11;

  pk = br_x509_decoder_get_pkey(&dc);
  if (pk == NULL) return -12;

  ts->ta.dn.data = ts->dn;
  ts->ta.dn.len = ts->dn_len;
  ts->ta.flags = BR_X509_TA_CA;
  ts->ta.pkey.key_type = pk->key_type;

  if (pk->key_type == BR_KEYTYPE_EC) {
    if (pk->key.ec.qlen == 0 || pk->key.ec.qlen > sizeof ts->pk_buf) {
      return -13;
    }
    memcpy(ts->pk_buf, pk->key.ec.q, pk->key.ec.qlen);
    ts->ta.pkey.key.ec.curve = pk->key.ec.curve;
    ts->ta.pkey.key.ec.q = ts->pk_buf;
    ts->ta.pkey.key.ec.qlen = pk->key.ec.qlen;
  } else if (pk->key_type == BR_KEYTYPE_RSA) {
    if (pk->key.rsa.nlen == 0 || pk->key.rsa.elen == 0 ||
        pk->key.rsa.nlen + pk->key.rsa.elen > sizeof ts->pk_buf) {
      return -14;
    }
    memcpy(ts->pk_buf, pk->key.rsa.n, pk->key.rsa.nlen);
    memcpy(ts->pk_buf + pk->key.rsa.nlen, pk->key.rsa.e, pk->key.rsa.elen);
    ts->ta.pkey.key.rsa.n = ts->pk_buf;
    ts->ta.pkey.key.rsa.nlen = pk->key.rsa.nlen;
    ts->ta.pkey.key.rsa.e = ts->pk_buf + pk->key.rsa.nlen;
    ts->ta.pkey.key.rsa.elen = pk->key.rsa.elen;
  } else {
    return -15;
  }
  return 0;
}

static int load_server_cred(ServerCred *cred) {
  DerBuf key_der;
  br_skey_decoder_context skc;
  const br_ec_private_key *ec;
  int rc;

  memset(cred, 0, sizeof *cred);
  rc = decode_pem_one(SERVER_CERT_PEM, sizeof SERVER_CERT_PEM - 1u,
                      "CERTIFICATE", &cred->cert_der);
  if (rc != 0) return rc;
  cred->chain[0].data = cred->cert_der.data;
  cred->chain[0].data_len = cred->cert_der.len;

  rc = decode_pem_one(SERVER_KEY_PEM, sizeof SERVER_KEY_PEM - 1u,
                      "EC PRIVATE KEY", &key_der);
  if (rc != 0) return rc;

  br_skey_decoder_init(&skc);
  br_skey_decoder_push(&skc, key_der.data, key_der.len);
  rc = br_skey_decoder_last_error(&skc);
  if (rc != 0) return rc;
  if (br_skey_decoder_key_type(&skc) != BR_KEYTYPE_EC) return -20;

  ec = br_skey_decoder_get_ec(&skc);
  if (ec == NULL || ec->xlen == 0 || ec->xlen > sizeof cred->key_x) {
    return -21;
  }
  memcpy(cred->key_x, ec->x, ec->xlen);
  cred->ec_key.curve = ec->curve;
  cred->ec_key.x = cred->key_x;
  cred->ec_key.xlen = ec->xlen;
  return 0;
}

/* Fixed static buffers so stack size stays bounded and malloc is never used. */
typedef struct {
  br_ssl_client_context cc;
  br_x509_minimal_context xc;
  br_ssl_server_context sc;
  unsigned char cli_iobuf[BR_SSL_BUFSIZE_BIDI];
  unsigned char srv_iobuf[BR_SSL_BUFSIZE_BIDI];
} TlsPair;

static TlsPair g_pair;

static int init_pair(TlsPair *p, const br_x509_trust_anchor *ta,
                     const ServerCred *cred, const char *sni) {
  memset(p, 0, sizeof *p);
  br_ssl_client_init_full(&p->cc, &p->xc, ta, 1u);
  br_ssl_engine_set_buffer(&p->cc.eng, p->cli_iobuf, sizeof p->cli_iobuf, 1);
  if (!br_ssl_client_reset(&p->cc, sni, 0)) {
    return -30;
  }

  br_ssl_server_init_full_ec(&p->sc, cred->chain, 1u, BR_KEYTYPE_EC,
                             &cred->ec_key);
  br_ssl_engine_set_buffer(&p->sc.eng, p->srv_iobuf, sizeof p->srv_iobuf, 1);
  if (!br_ssl_server_reset(&p->sc)) {
    return -31;
  }
  return 0;
}

static void pump_app(br_ssl_engine_context *c_eng,
                     br_ssl_engine_context *s_eng,
                     int *cli_sent, int *srv_sent,
                     unsigned char cli_got[4], size_t *cli_got_len,
                     unsigned char srv_got[4], size_t *srv_got_len,
                     int *cli_closing, int *srv_closing) {
  unsigned cs = br_ssl_engine_current_state(c_eng);
  unsigned ss = br_ssl_engine_current_state(s_eng);

  if (!*cli_sent && (cs & BR_SSL_SENDAPP) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_sendapp_buf(c_eng, &len);
    if (len >= 4u) {
      memcpy(buf, "ping", 4u);
      br_ssl_engine_sendapp_ack(c_eng, 4u);
      br_ssl_engine_flush(c_eng, 0);
      *cli_sent = 1;
    }
  }
  if ((ss & BR_SSL_RECVAPP) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_recvapp_buf(s_eng, &len);
    size_t take = 4u - *srv_got_len;
    if (len < take) take = len;
    if (take > 0) {
      memcpy(srv_got + *srv_got_len, buf, take);
      *srv_got_len += take;
    }
    br_ssl_engine_recvapp_ack(s_eng, len);
  }
  if (*srv_got_len == 4u && !*srv_sent && (ss & BR_SSL_SENDAPP) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_sendapp_buf(s_eng, &len);
    if (len >= 4u) {
      memcpy(buf, "pong", 4u);
      br_ssl_engine_sendapp_ack(s_eng, 4u);
      br_ssl_engine_flush(s_eng, 0);
      *srv_sent = 1;
    }
  }
  if ((cs & BR_SSL_RECVAPP) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_recvapp_buf(c_eng, &len);
    size_t take = 4u - *cli_got_len;
    if (len < take) take = len;
    if (take > 0) {
      memcpy(cli_got + *cli_got_len, buf, take);
      *cli_got_len += take;
    }
    br_ssl_engine_recvapp_ack(c_eng, len);
  }
  if (*cli_got_len == 4u && !*cli_closing) {
    br_ssl_engine_close(c_eng);
    *cli_closing = 1;
  }
  if (*srv_sent && *cli_closing && !*srv_closing) {
    br_ssl_engine_close(s_eng);
    *srv_closing = 1;
  }
}

/* Runs one full TLS handshake over in-memory buffers.
   Returns 0 on clean ping/pong exchange, or positive BearSSL client error
   code on TLS failure, or negative on internal/protocol stall. */
static int run_mem_handshake(const br_x509_trust_anchor *ta,
                             const ServerCred *cred, const char *sni) {
  int rc;
  int steps;
  int cli_sent = 0, srv_sent = 0;
  int cli_closing = 0, srv_closing = 0;
  unsigned char cli_got[4];
  unsigned char srv_got[4];
  size_t cli_got_len = 0, srv_got_len = 0;

  rc = init_pair(&g_pair, ta, cred, sni);
  if (rc != 0) return rc;

  for (steps = 0; steps < 20000; steps++) {
    int moved = 0;
    unsigned cs = br_ssl_engine_current_state(&g_pair.cc.eng);
    unsigned ss = br_ssl_engine_current_state(&g_pair.sc.eng);

    if ((cs & BR_SSL_SENDREC) != 0 && (ss & BR_SSL_RECVREC) != 0) {
      size_t slen = 0, rlen = 0, n;
      unsigned char *sbuf = br_ssl_engine_sendrec_buf(&g_pair.cc.eng, &slen);
      unsigned char *rbuf = br_ssl_engine_recvrec_buf(&g_pair.sc.eng, &rlen);
      n = slen < rlen ? slen : rlen;
      if (n > 0) {
        memcpy(rbuf, sbuf, n);
        br_ssl_engine_sendrec_ack(&g_pair.cc.eng, n);
        br_ssl_engine_recvrec_ack(&g_pair.sc.eng, n);
        moved = 1;
      }
    }
    if ((ss & BR_SSL_SENDREC) != 0 && (cs & BR_SSL_RECVREC) != 0) {
      size_t slen = 0, rlen = 0, n;
      unsigned char *sbuf = br_ssl_engine_sendrec_buf(&g_pair.sc.eng, &slen);
      unsigned char *rbuf = br_ssl_engine_recvrec_buf(&g_pair.cc.eng, &rlen);
      n = slen < rlen ? slen : rlen;
      if (n > 0) {
        memcpy(rbuf, sbuf, n);
        br_ssl_engine_sendrec_ack(&g_pair.sc.eng, n);
        br_ssl_engine_recvrec_ack(&g_pair.cc.eng, n);
        moved = 1;
      }
    }

    pump_app(&g_pair.cc.eng, &g_pair.sc.eng,
             &cli_sent, &srv_sent,
             cli_got, &cli_got_len, srv_got, &srv_got_len,
             &cli_closing, &srv_closing);

    cs = br_ssl_engine_current_state(&g_pair.cc.eng);
    ss = br_ssl_engine_current_state(&g_pair.sc.eng);
    if (cs == BR_SSL_CLOSED && ss == BR_SSL_CLOSED) {
      break;
    }
    if (cs == BR_SSL_CLOSED && br_ssl_engine_last_error(&g_pair.cc.eng) != 0) {
      return br_ssl_engine_last_error(&g_pair.cc.eng);
    }
    if (!moved) {
      /* Allow one extra pass after pump_app activates SENDREC. */
      if ((cs & BR_SSL_SENDREC) == 0 && (ss & BR_SSL_SENDREC) == 0) {
        break;
      }
    }
  }

  rc = br_ssl_engine_last_error(&g_pair.cc.eng);
  if (rc != 0) return rc;
  rc = br_ssl_engine_last_error(&g_pair.sc.eng);
  if (rc != 0) return -100 - rc;
  if (srv_got_len != 4u || memcmp(srv_got, "ping", 4u) != 0) return -40;
  if (cli_got_len != 4u || memcmp(cli_got, "pong", 4u) != 0) return -41;
  return 0;
}

static int set_nonblock(int fd) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) return -1;
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int pump_fd(int fd, br_ssl_engine_context *eng, short revents) {
  if ((revents & POLLOUT) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_sendrec_buf(eng, &len);
    if (len > 0) {
      ssize_t w = write(fd, buf, len);
      if (w > 0) {
        br_ssl_engine_sendrec_ack(eng, (size_t)w);
      } else if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        return -1;
      }
    }
  }
  if ((revents & (POLLIN | POLLHUP)) != 0) {
    size_t len = 0;
    unsigned char *buf = br_ssl_engine_recvrec_buf(eng, &len);
    if (len > 0) {
      ssize_t r = read(fd, buf, len);
      if (r > 0) {
        br_ssl_engine_recvrec_ack(eng, (size_t)r);
      } else if (r == 0) {
        return 1; /* peer closed TCP */
      } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        return -2;
      }
    }
  }
  return 0;
}

/* Runs one full TLS handshake over loopback TCP (127.0.0.1) in one process. */
static int run_loopback_handshake(const br_x509_trust_anchor *ta,
                                  const ServerCred *cred, const char *sni) {
  int lfd = -1, cfd = -1, sfd = -1;
  int one = 1;
  struct sockaddr_in addr;
  socklen_t alen = sizeof addr;
  int rc;
  int steps;
  int cli_sent = 0, srv_sent = 0;
  int cli_closing = 0, srv_closing = 0;
  unsigned char cli_got[4];
  unsigned char srv_got[4];
  size_t cli_got_len = 0, srv_got_len = 0;

  lfd = socket(AF_INET, SOCK_STREAM, 0);
  if (lfd < 0) return -50;
  setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  if (bind(lfd, (struct sockaddr *)&addr, sizeof addr) != 0) {
    int e = errno;
    close(lfd);
    return -1000 - e;
  }
  if (listen(lfd, 1) != 0) {
    int e = errno;
    close(lfd);
    return -2000 - e;
  }
  if (getsockname(lfd, (struct sockaddr *)&addr, &alen) != 0) {
    close(lfd);
    return -51;
  }

  cfd = socket(AF_INET, SOCK_STREAM, 0);
  if (cfd < 0) {
    close(lfd);
    return -52;
  }
  if (set_nonblock(cfd) != 0) {
    close(cfd);
    close(lfd);
    return -53;
  }
  if (connect(cfd, (struct sockaddr *)&addr, sizeof addr) != 0 &&
      errno != EINPROGRESS) {
    int e = errno;
    close(cfd);
    close(lfd);
    return -3000 - e;
  }

  sfd = accept(lfd, NULL, NULL);
  close(lfd);
  lfd = -1;
  if (sfd < 0) {
    int e = errno;
    close(cfd);
    return -4000 - e;
  }
  if (set_nonblock(sfd) != 0) {
    close(sfd);
    close(cfd);
    return -54;
  }

  rc = init_pair(&g_pair, ta, cred, sni);
  if (rc != 0) {
    close(sfd);
    close(cfd);
    return rc;
  }

  for (steps = 0; steps < 20000; steps++) {
    struct pollfd pfds[2];
    unsigned cs, ss;
    int pr, pr1, pr2;

    pump_app(&g_pair.cc.eng, &g_pair.sc.eng,
             &cli_sent, &srv_sent,
             cli_got, &cli_got_len, srv_got, &srv_got_len,
             &cli_closing, &srv_closing);

    cs = br_ssl_engine_current_state(&g_pair.cc.eng);
    ss = br_ssl_engine_current_state(&g_pair.sc.eng);
    if (cs == BR_SSL_CLOSED && ss == BR_SSL_CLOSED) {
      break;
    }

    pfds[0].fd = cfd;
    pfds[0].events = 0;
    pfds[0].revents = 0;
    if ((cs & BR_SSL_SENDREC) != 0) pfds[0].events |= POLLOUT;
    if ((cs & BR_SSL_RECVREC) != 0) pfds[0].events |= POLLIN;

    pfds[1].fd = sfd;
    pfds[1].events = 0;
    pfds[1].revents = 0;
    if ((ss & BR_SSL_SENDREC) != 0) pfds[1].events |= POLLOUT;
    if ((ss & BR_SSL_RECVREC) != 0) pfds[1].events |= POLLIN;

    if (pfds[0].events == 0 && pfds[1].events == 0) {
      break;
    }
    pr = poll(pfds, 2, 2000);
    if (pr < 0) {
      if (errno == EINTR) continue;
      close(sfd);
      close(cfd);
      return -55;
    }
    if (pr == 0) {
      close(sfd);
      close(cfd);
      return -56;
    }
    pr1 = pump_fd(cfd, &g_pair.cc.eng, pfds[0].revents);
    pr2 = pump_fd(sfd, &g_pair.sc.eng, pfds[1].revents);
    if (pr1 < 0 || pr2 < 0) {
      close(sfd);
      close(cfd);
      return -57;
    }
    if (pr1 > 0 || pr2 > 0) {
      break;
    }
  }

  close(sfd);
  close(cfd);

  rc = br_ssl_engine_last_error(&g_pair.cc.eng);
  if (rc != 0) return rc;
  rc = br_ssl_engine_last_error(&g_pair.sc.eng);
  if (rc != 0) return -100 - rc;
  if (srv_got_len != 4u || memcmp(srv_got, "ping", 4u) != 0) return -60;
  if (cli_got_len != 4u || memcmp(cli_got, "pong", 4u) != 0) return -61;
  return 0;
}

static int read_file_buf(const char *path, char *buf, size_t cap,
                         size_t *out_len) {
  FILE *f = fopen(path, "rb");
  size_t n;
  if (f == NULL) return -1;
  n = fread(buf, 1u, cap, f);
  if (ferror(f) || !feof(f)) {
    fclose(f);
    return -2;
  }
  fclose(f);
  *out_len = n;
  return 0;
}

static int print_sizes(void) {
  printf("sizeof(br_ssl_client_context) = %zu\n", sizeof(br_ssl_client_context));
  printf("sizeof(br_ssl_server_context) = %zu\n", sizeof(br_ssl_server_context));
  printf("sizeof(br_x509_minimal_context) = %zu\n", sizeof(br_x509_minimal_context));
  printf("BR_SSL_BUFSIZE_MONO = %u\n", (unsigned)BR_SSL_BUFSIZE_MONO);
  printf("BR_SSL_BUFSIZE_BIDI = %u\n", (unsigned)BR_SSL_BUFSIZE_BIDI);
  printf("client_total_mono = %zu\n",
         sizeof(br_ssl_client_context) + sizeof(br_x509_minimal_context) +
         (size_t)BR_SSL_BUFSIZE_MONO);
  printf("client_total_bidi = %zu\n",
         sizeof(br_ssl_client_context) + sizeof(br_x509_minimal_context) +
         (size_t)BR_SSL_BUFSIZE_BIDI);
  printf("server_total_bidi = %zu\n",
         sizeof(br_ssl_server_context) + (size_t)BR_SSL_BUFSIZE_BIDI);
  return 0;
}

int main(int argc, char **argv) {
  int mem_only = 0;
  const char *ca_path = NULL;
  char ca_file_buf[8192];
  const char *ca_pem = TEST_CA_PEM_DEFAULT;
  size_t ca_pem_len = sizeof TEST_CA_PEM_DEFAULT - 1u;
  TaStorage ta_good;
  TaStorage ta_wrong;
  ServerCred cred;
  int rc;
  int rc_ta;
  int rc_host;

  signal(SIGPIPE, SIG_IGN);

  if (argc == 2 && strcmp(argv[1], "--sizes") == 0) {
    return print_sizes();
  }
  if (argc == 1) {
    /* Use embedded test CA PEM bytes. */
  } else if (argc == 2 && strcmp(argv[1], "--mem-only") == 0) {
    mem_only = 1;
  } else if (argc == 2 && argv[1][0] != '-') {
    ca_path = argv[1];
  } else if (argc == 3 && strcmp(argv[1], "--mem-only") == 0) {
    mem_only = 1;
    ca_path = argv[2];
  } else {
    fputs("usage: tls-probe [--sizes | [--mem-only] [ca.crt.txt]]\n", stderr);
    return 2;
  }

  if (ca_path != NULL) {
    if (read_file_buf(ca_path, ca_file_buf, sizeof ca_file_buf, &ca_pem_len) != 0) {
      return fail("read-ca", errno);
    }
    ca_pem = ca_file_buf;
  }

  rc = load_ta_from_pem(ca_pem, ca_pem_len, &ta_good);
  if (rc != 0) return fail("load-ca", rc);

  rc = load_ta_from_pem(WRONG_CA_PEM, sizeof WRONG_CA_PEM - 1u, &ta_wrong);
  if (rc != 0) return fail("load-wrong-ca", rc);

  rc = load_server_cred(&cred);
  if (rc != 0) return fail("load-server", rc);

  rc = run_mem_handshake(&ta_good.ta, &cred, "localhost");
  if (rc != 0) return fail("mem-handshake", rc);

  if (!mem_only) {
    rc = run_loopback_handshake(&ta_good.ta, &cred, "localhost");
    if (rc != 0) return fail("loopback-handshake", rc);
  }

  /* Control 1: wrong trust anchor must fail with BR_ERR_X509_NOT_TRUSTED. */
  rc_ta = run_mem_handshake(&ta_wrong.ta, &cred, "localhost");
  if (rc_ta != BR_ERR_X509_NOT_TRUSTED) {
    return fail("control-wrong-ta", rc_ta);
  }

  /* Control 2: wrong host name must fail with BR_ERR_X509_BAD_SERVER_NAME. */
  rc_host = run_mem_handshake(&ta_good.ta, &cred, "wrong.example.test");
  if (rc_host != BR_ERR_X509_BAD_SERVER_NAME) {
    return fail("control-wrong-host", rc_host);
  }

  printf("PROBE OK tls bearssl-0.6 mem ok loopback %s ctrl-ta %d ctrl-host %d\n",
         mem_only ? "skip" : "ok", rc_ta, rc_host);
  return 0;
}
