/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * LinghuCast 的 HDCP 2.x sink（receiver）—— C/OpenSSL 实现（移植自外部 PoC，
 * 算法与 PoC 的 Python 版一致：RSA-OAEP、AES-CTR dkey、HMAC-SHA256、pairing）。
 *
 * 密钥材料不入库：从目录 $LINGHU_CAST_HDCP_DIR（默认 /var/lib/linghu/cast/hdcp）读
 *   hdcp_rx.pem（RSA 私钥）、cert.bin（522 字节 certrx）、lc128.hex（32 hex 字符）、
 *   pd（可选，默认 0）。环境变量 LINGHU_CAST_HDCP 选版本：HDCP2.1（pd=0）/ HDCP2.0（pd=1）。
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/err.h>
#include <openssl/sha.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "linghu.h"
#include "linghu_internal.h"

#define CERT_LEN 522

static int hdcp_msg_len(uint8_t id)
{
  switch (id) {
  case 1: return 1;
  case 2: return 9;    /* AKE_Init */
  case 3: return 524;  /* AKE_Send_Cert */
  case 4: return 129;  /* AKE_No_Stored_km */
  case 5: return 145;  /* AKE_Stored_km */
  case 6: return 9;    /* AKE_Send_rrx */
  case 7: return 33;   /* AKE_Send_H_prime */
  case 8: return 17;   /* AKE_Send_Pairing_Info */
  case 9: return 9;    /* LC_Init */
  case 12: return 33;  /* LC_Send_L_prime */
  case 13: return 25;  /* SKE_Send_Eks */
  default: return -1;
  }
}

void ll__hdcp_hmac256(const unsigned char *key, size_t klen,
                    const unsigned char *data, size_t dlen,
                    unsigned char out[32])
{
  unsigned int l = 0;
  HMAC(EVP_sha256(), key, (int)klen, data, dlen, out, &l);
}

static void aes_ctr_keystream(const unsigned char key[16], const unsigned char iv[16],
                              unsigned char *out, size_t n)
{
  unsigned char zeros[512];
  if (n > sizeof zeros) n = sizeof zeros;
  memset(zeros, 0, n);
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  int outl = 0;
  EVP_EncryptInit_ex(ctx, EVP_aes_128_ctr(), NULL, key, iv);
  EVP_EncryptUpdate(ctx, out, &outl, zeros, (int)n);
  EVP_CIPHER_CTX_free(ctx);
}

void ll__hdcp_derive_dkey(const unsigned char km[16], const unsigned char *rn, size_t rnlen,
                        const unsigned char rtx[8], uint64_t ctr,
                        unsigned char out[16])
{
  unsigned char key[16], rnp[16], iv[16];
  memset(rnp, 0, sizeof rnp);
  if (rnlen > 16) rnlen = 16;
  memcpy(rnp + (16 - rnlen), rn, rnlen);
  for (int i = 0; i < 16; i++) key[i] = (unsigned char)(km[i] ^ rnp[i]);
  memcpy(iv, rtx, 8);
  for (int i = 0; i < 8; i++) iv[8 + i] = (unsigned char)(ctr >> (56 - 8 * i));
  aes_ctr_keystream(key, iv, out, 16);
}

static void aes_ecb_block(const unsigned char key[16], const unsigned char in[16],
                          unsigned char out[16])
{
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  int l = 0;
  EVP_EncryptInit_ex(ctx, EVP_aes_128_ecb(), NULL, key, NULL);
  EVP_CIPHER_CTX_set_padding(ctx, 0);
  EVP_EncryptUpdate(ctx, out, &l, in, 16);
  EVP_CIPHER_CTX_free(ctx);
}

static bool rsa_oaep_decrypt(EVP_PKEY *pkey, const unsigned char in[128],
                             unsigned char out[128], size_t *outlen)
{
  EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(pkey, NULL);
  if (!ctx) return false;
  bool ok = false;
  if (EVP_PKEY_decrypt_init(ctx) > 0 &&
      EVP_PKEY_CTX_set_rsa_padding(ctx, RSA_PKCS1_OAEP_PADDING) > 0 &&
      EVP_PKEY_CTX_set_rsa_oaep_md(ctx, EVP_sha256()) > 0 &&
      EVP_PKEY_CTX_set_rsa_mgf1_md(ctx, EVP_sha256()) > 0) {
    size_t l = *outlen;
    if (EVP_PKEY_decrypt(ctx, out, &l, in, 128) > 0) {
      *outlen = l;
      ok = true;
    }
  }
  EVP_PKEY_CTX_free(ctx);
  return ok;
}

typedef struct {
  EVP_PKEY *pkey;
  unsigned char cert[CERT_LEN];
  unsigned char lc128[16];
  int pd;
  int port;
  int listen_fd;
  pthread_t th;
  bool started;
  volatile int run;
  volatile int authenticated;
  unsigned char rtx[8], rrx[8], km[16], kd[32], rn[8], ks[16], riv[8];
  bool have_rtx, have_rn;
  unsigned char content_key[16];
} hdcp_state_t;

static hdcp_state_t g_hdcp;

static int read_file(const char *path, unsigned char *buf, size_t cap, size_t *outlen)
{
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  size_t n = fread(buf, 1, cap, f);
  fclose(f);
  if (!n) return -1;
  *outlen = n;
  return 0;
}

static int hex2bytes(const char *hex, unsigned char *out, size_t n)
{
  for (size_t i = 0; i < n; i++) {
    unsigned v = 0;
    for (int k = 0; k < 2; k++) {
      char c = hex[i * 2 + k];
      unsigned d;
      if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
      else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
      else return -1;
      v = v * 16 + d;
    }
    out[i] = (unsigned char)v;
  }
  return 0;
}

static bool hdcp_load(void)
{
  const char *dir = getenv("LINGHU_CAST_HDCP_DIR");
  if (!dir || !*dir) dir = "/var/lib/linghu/cast/hdcp";
  char path[512];
  snprintf(path, sizeof path, "%s/hdcp_rx.pem", dir);
  FILE *f = fopen(path, "r");
  if (!f) return false;
  g_hdcp.pkey = PEM_read_PrivateKey(f, NULL, NULL, NULL);
  fclose(f);
  if (!g_hdcp.pkey) return false;

  snprintf(path, sizeof path, "%s/cert.bin", dir);
  size_t n = 0;
  if (read_file(path, g_hdcp.cert, sizeof g_hdcp.cert, &n) != 0 || n != CERT_LEN)
    return false;

  snprintf(path, sizeof path, "%s/lc128.hex", dir);
  char hex[64] = { 0 };
  if (read_file(path, (unsigned char *)hex, sizeof hex - 1, &n) != 0) return false;
  if (hex2bytes(hex, g_hdcp.lc128, 16) != 0) return false;

  const char *v = getenv("LINGHU_CAST_HDCP");
  g_hdcp.pd = (v && strcmp(v, "HDCP2.0") == 0) ? 1 : 0;
  return true;
}

static bool send_all(int fd, const void *data, size_t n)
{
  const unsigned char *p = data;
  while (n) {
    ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
    if (w <= 0) return false;
    p += w;
    n -= (size_t)w;
  }
  return true;
}

static bool recv_exact(int fd, void *buf, size_t n)
{
  unsigned char *p = buf;
  while (n) {
    ssize_t r = recv(fd, p, n, 0);
    if (r <= 0) return false;
    p += r;
    n -= (size_t)r;
  }
  return true;
}

static void hdcp_session(int fd)
{
  unsigned char msg[1024];
  memset(g_hdcp.rtx, 0, sizeof g_hdcp.rtx);
  memset(g_hdcp.rrx, 0, sizeof g_hdcp.rrx);
  g_hdcp.have_rtx = false;
  g_hdcp.have_rn = false;
  g_hdcp.authenticated = 0;

  for (;;) {
    uint8_t id;
    if (!recv_exact(fd, &id, 1)) break;
    int len = hdcp_msg_len(id);
    if (len < 0) break;
    size_t plen = (size_t)len - 1;
    if (plen > sizeof msg) break;
    if (plen && !recv_exact(fd, msg, plen)) break;

    if (id == 2) {
      memcpy(g_hdcp.rtx, msg, 8);
      g_hdcp.have_rtx = true;
      unsigned char out[CERT_LEN + 2];
      out[0] = 3;
      out[1] = 0;
      memcpy(out + 2, g_hdcp.cert, CERT_LEN);
      if (!send_all(fd, out, sizeof out)) break;
    } else if (id == 4) {
      unsigned char km[128];
      size_t klen = sizeof km;
      if (!rsa_oaep_decrypt(g_hdcp.pkey, msg, km, &klen) || klen != 16) {
        fprintf(stderr, "[cast_hdcp] rsa decrypt failed klen=%zu\n", klen);
        ERR_print_errors_fp(stderr);
        break;
      }
      memcpy(g_hdcp.km, km, 16);
      if (RAND_bytes(g_hdcp.rrx, 8) != 1) break;
      unsigned char zeros8[8] = { 0 };
      ll__hdcp_derive_dkey(g_hdcp.km, zeros8, 8, g_hdcp.rtx, 0, g_hdcp.kd);
      ll__hdcp_derive_dkey(g_hdcp.km, zeros8, 8, g_hdcp.rtx, 1, g_hdcp.kd + 16);
      unsigned char m6[9] = { 6 };
      memcpy(m6 + 1, g_hdcp.rrx, 8);
      if (!send_all(fd, m6, sizeof m6)) break;

      unsigned char head[16];
      size_t hl = 0;
      memcpy(head, g_hdcp.rtx, 8);
      hl = 8;
      if (g_hdcp.pd == 1) {
        head[hl++] = 1; head[hl++] = 0; head[hl++] = 0;
        head[hl++] = 1; head[hl++] = 0; head[hl++] = 0;
      }
      unsigned char h[32];
      ll__hdcp_hmac256(g_hdcp.kd, 32, head, hl, h);
      unsigned char m7[33] = { 7 };
      memcpy(m7 + 1, h, 32);
      if (!send_all(fd, m7, sizeof m7)) break;

      /* pairing info: Ekh(km) = km XOR AES-ECB(kh, rtx || 0^8), kh = SHA256(d)[:16] */
      BIGNUM *d = NULL;
      unsigned char kh[16];
      if (EVP_PKEY_get_bn_param(g_hdcp.pkey, "d", &d) && d) {
        unsigned char dbuf[128];
        if (BN_bn2binpad(d, dbuf, 128) == 128) {
          unsigned char sh[32];
          SHA256(dbuf, 128, sh);
          memcpy(kh, sh, 16);
        }
        BN_free(d);
      }
      unsigned char m[16];
      memcpy(m, g_hdcp.rtx, 8);
      memset(m + 8, 0, 8);
      unsigned char enc[16];
      aes_ecb_block(kh, m, enc);
      unsigned char m8[17] = { 8 };
      for (int i = 0; i < 16; i++) m8[1 + i] = (unsigned char)(g_hdcp.km[i] ^ enc[i]);
      if (!send_all(fd, m8, sizeof m8)) break;
    } else if (id == 9) {
      memcpy(g_hdcp.rn, msg, 8);
      g_hdcp.have_rn = true;
      unsigned char key[32];
      memcpy(key, g_hdcp.kd, 32);
      unsigned char rp[32];
      memset(rp, 0, sizeof rp);
      memcpy(rp + 24, g_hdcp.rrx, 8);
      for (int i = 0; i < 32; i++) key[i] ^= rp[i];
      unsigned char lp[32];
      ll__hdcp_hmac256(key, 32, g_hdcp.rn, 8, lp);
      unsigned char m12[33] = { 12 };
      memcpy(m12 + 1, lp, 32);
      if (!send_all(fd, m12, sizeof m12)) break;
    } else if (id == 13) {
      unsigned char dkey2[16];
      ll__hdcp_derive_dkey(g_hdcp.km, g_hdcp.rn, 8, g_hdcp.rtx, 2, dkey2);
      unsigned char rp[16];
      memset(rp, 0, sizeof rp);
      memcpy(rp + 8, g_hdcp.rrx, 8);
      memcpy(g_hdcp.riv, msg + 16, 8);   /* SKE_Send_Eks 尾部的 riv */
      for (int i = 0; i < 16; i++)
        g_hdcp.ks[i] = (unsigned char)(msg[i] ^ dkey2[i] ^ rp[i]);
      for (int i = 0; i < 16; i++)
        g_hdcp.content_key[i] = (unsigned char)(g_hdcp.ks[i] ^ g_hdcp.lc128[i]);
      g_hdcp.authenticated = 1;
      ll__cast_mark_hdcp(true);
    }
  }
}

static void *hdcp_serve(void *arg)
{
  (void)arg;
  while (g_hdcp.run) {
    struct pollfd pfd = { .fd = g_hdcp.listen_fd, .events = POLLIN };
    int pr = poll(&pfd, 1, 200);
    if (pr <= 0) continue;
    int c = accept(g_hdcp.listen_fd, NULL, NULL);
    if (c < 0) continue;
    hdcp_session(c);
    close(c);
  }
  return NULL;
}

bool ll__cast_hdcp_pes_params(unsigned char key[16], unsigned char riv[8])
{
  if (!g_hdcp.authenticated) return false;
  memcpy(key, g_hdcp.content_key, 16);
  memcpy(riv, g_hdcp.riv, 8);
  return true;
}

const char *ll__cast_hdcp_version(void)
{
  const char *v = getenv("LINGHU_CAST_HDCP");
  if (v && strcmp(v, "HDCP2.0") == 0) return "HDCP2.0";
  return "HDCP2.1";
}

int ll__cast_hdcp_start(void)
{
  const char *v = getenv("LINGHU_CAST_HDCP");
  if (!v || !*v || strcmp(v, "0") == 0 || strcmp(v, "none") == 0) return 0;
  if (g_hdcp.started) return g_hdcp.port;
  if (!hdcp_load()) return 0;

  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return 0;
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_addr.s_addr = htonl(INADDR_ANY);
  sa.sin_port = 0;
  if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0) { close(fd); return 0; }
  if (listen(fd, 4) < 0) { close(fd); return 0; }
  socklen_t sl = sizeof sa;
  if (getsockname(fd, (struct sockaddr *)&sa, &sl) < 0) { close(fd); return 0; }
  g_hdcp.listen_fd = fd;
  g_hdcp.port = ntohs(sa.sin_port);
  g_hdcp.run = 1;
  if (pthread_create(&g_hdcp.th, NULL, hdcp_serve, NULL) != 0) {
    close(fd);
    g_hdcp.listen_fd = -1;
    g_hdcp.port = 0;
    return 0;
  }
  g_hdcp.started = true;
  return g_hdcp.port;
}

void ll__cast_hdcp_stop(void)
{
  if (!g_hdcp.started) return;
  g_hdcp.run = 0;
  pthread_join(g_hdcp.th, NULL);
  if (g_hdcp.listen_fd >= 0) close(g_hdcp.listen_fd);
  g_hdcp.listen_fd = -1;
  g_hdcp.port = 0;
  g_hdcp.started = false;
  g_hdcp.authenticated = 0;
  if (g_hdcp.pkey) { EVP_PKEY_free(g_hdcp.pkey); g_hdcp.pkey = NULL; }
  ll__cast_mark_hdcp(false);
}
