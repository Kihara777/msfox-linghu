/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * HDCP 2.x 内容加解密（HDCP IIA 2.1 §3.4–3.6）：
 *   - AES-128-CTR，key = ks XOR lc128，counter block p = (riv XOR streamCtr) || inputCtr
 *   - PES_private_data（16 字节，Table 3.1）打包/解析
 */
#define _GNU_SOURCE
#include <openssl/evp.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "linghu.h"
#include "linghu_internal.h"

static void hdcp_counter_block(unsigned char out[16], const unsigned char riv[8],
                               uint32_t stream_ctr, uint64_t input_ctr)
{
  memcpy(out, riv, 8);
  out[4] ^= (unsigned char)(stream_ctr >> 24);
  out[5] ^= (unsigned char)(stream_ctr >> 16);
  out[6] ^= (unsigned char)(stream_ctr >> 8);
  out[7] ^= (unsigned char)stream_ctr;
  for (int i = 0; i < 8; i++)
    out[8 + i] = (unsigned char)(input_ctr >> (56 - 8 * i));
}

/* 加密/解密同一函数（XOR keystream）。input_ctr 按 16 字节块递增。 */
void ll__hdcp_pes_crypt(const unsigned char key[16], const unsigned char riv[8],
                        uint32_t stream_ctr, uint64_t *input_ctr,
                        unsigned char *data, size_t len)
{
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return;
  EVP_EncryptInit_ex(ctx, EVP_aes_128_ecb(), NULL, key, NULL);
  EVP_CIPHER_CTX_set_padding(ctx, 0);
  size_t off = 0;
  while (off < len) {
    unsigned char blk[16], ks[16];
    int l = 0;
    hdcp_counter_block(blk, riv, stream_ctr, *input_ctr);
    EVP_EncryptUpdate(ctx, ks, &l, blk, 16);
    size_t n = len - off < 16 ? len - off : 16;
    for (size_t i = 0; i < n; i++) data[off + i] ^= ks[i];
    off += n;
    (*input_ctr)++;
  }
  EVP_CIPHER_CTX_free(ctx);
}

struct hdcp_bw { unsigned char *buf; int pos; };

static void bw_put(struct hdcp_bw *w, uint64_t v, int nbits)
{
  for (int i = nbits - 1; i >= 0; i--) {
    int byte = w->pos >> 3;
    int bit = 7 - (w->pos & 7);
    if ((v >> i) & 1) w->buf[byte] |= (unsigned char)(1u << bit);
    w->pos++;
  }
}

/* Table 3.1：PES Header HDCP Private Data */
void ll__hdcp_pes_pack_private(unsigned char out[16], uint32_t stream_ctr, uint64_t input_ctr)
{
  memset(out, 0, 16);
  struct hdcp_bw w = { out, 0 };
  bw_put(&w, 0, 13);
  bw_put(&w, (stream_ctr >> 30) & 0x3, 2);
  bw_put(&w, 1, 1);
  bw_put(&w, (stream_ctr >> 15) & 0x7FFF, 15);
  bw_put(&w, 1, 1);
  bw_put(&w, stream_ctr & 0x7FFF, 15);
  bw_put(&w, 1, 1);
  bw_put(&w, 0, 11);
  bw_put(&w, (input_ctr >> 60) & 0xF, 4);
  bw_put(&w, 1, 1);
  bw_put(&w, (input_ctr >> 45) & 0x7FFF, 15);
  bw_put(&w, 1, 1);
  bw_put(&w, (input_ctr >> 30) & 0x7FFF, 15);
  bw_put(&w, 1, 1);
  bw_put(&w, (input_ctr >> 15) & 0x7FFF, 15);
  bw_put(&w, 1, 1);
  bw_put(&w, input_ctr & 0x7FFF, 15);
  bw_put(&w, 1, 1);
}

static uint64_t br_get(const unsigned char *b, int *pos, int nbits)
{
  uint64_t v = 0;
  for (int i = 0; i < nbits; i++) {
    int p = *pos;
    v = (v << 1) | ((b[p >> 3] >> (7 - (p & 7))) & 1);
    (*pos)++;
  }
  return v;
}

int ll__hdcp_pes_unpack_private(const unsigned char in[16], uint32_t *stream_ctr,
                                uint64_t *input_ctr)
{
  int p = 0;
  (void)br_get(in, &p, 13);
  uint32_t sc = (uint32_t)(br_get(in, &p, 2) << 30);
  if (br_get(in, &p, 1) != 1) return -1;
  sc |= (uint32_t)(br_get(in, &p, 15) << 15);
  if (br_get(in, &p, 1) != 1) return -1;
  sc |= (uint32_t)br_get(in, &p, 15);
  if (br_get(in, &p, 1) != 1) return -1;
  (void)br_get(in, &p, 11);
  uint64_t ic = (uint64_t)br_get(in, &p, 4) << 60;
  if (br_get(in, &p, 1) != 1) return -1;
  ic |= (uint64_t)br_get(in, &p, 15) << 45;
  if (br_get(in, &p, 1) != 1) return -1;
  ic |= (uint64_t)br_get(in, &p, 15) << 30;
  if (br_get(in, &p, 1) != 1) return -1;
  ic |= (uint64_t)br_get(in, &p, 15) << 15;
  if (br_get(in, &p, 1) != 1) return -1;
  ic |= (uint64_t)br_get(in, &p, 15);
  if (br_get(in, &p, 1) != 1) return -1;
  *stream_ctr = sc;
  *input_ctr = ic;
  return 0;
}
