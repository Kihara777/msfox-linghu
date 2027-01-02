/* SPDX-License-Identifier: LicenseRef-MITNC-1.1 */
#ifndef LINGHU_INTERNAL_H
#define LINGHU_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int ll__read_text(const char *path, char *buf, size_t buflen);
bool ll__read_double(const char *path, double *out);
bool ll__read_long(const char *path, long *out);
int ll__write_text(const char *path, const char *s);
int ll__exec_capture(const char *const argv[], char *out, size_t outlen, int *exit_code);
/* cast 录制转码（GStreamer；codec=h264/hevc 时用） */
int ll__cast_record_open(const char *path, const char *codec);
void ll__cast_record_push(const unsigned char *data, size_t len);
void ll__cast_record_close(void);

/* cast 流线程的测试入口（绕过 P2P，直连假 source） */
int ll__cast_stream_test_start(const char *host, int port);
void ll__cast_stream_test_stop(void);

/* 按 hwmon 的 name 找 /sys/class/hwmon/hwmonN；0 = 找到 */
int ll__hwmon_dir(const char *name, char *dir, size_t dirlen);

/* HDCP 2.x PES 内容加解密（HDCP IIA 2.1 §3.4–3.6） */
void ll__hdcp_pes_crypt(const unsigned char key[16], const unsigned char riv[8],
                        uint32_t stream_ctr, uint64_t *input_ctr,
                        unsigned char *data, size_t len);
void ll__hdcp_pes_pack_private(unsigned char out[16], uint32_t stream_ctr, uint64_t input_ctr);
int ll__hdcp_pes_unpack_private(const unsigned char in[16], uint32_t *stream_ctr,
                                uint64_t *input_ctr);
bool ll__cast_hdcp_pes_params(unsigned char key[16], unsigned char riv[8]);

/* HDCP 2.x sink（OpenSSL） */
void ll__hdcp_hmac256(const unsigned char *key, size_t klen,
                      const unsigned char *data, size_t dlen, unsigned char out[32]);
void ll__hdcp_derive_dkey(const unsigned char km[16], const unsigned char *rn, size_t rnlen,
                          const unsigned char rtx[8], uint64_t ctr, unsigned char out[16]);
const char *ll__cast_hdcp_version(void);
int ll__cast_hdcp_start(void);
void ll__cast_hdcp_stop(void);
void ll__cast_mark_hdcp(bool ok);

/* cast 的视频解码输出（GStreamer → v4l2loopback） */
int ll__cast_video_start(const char *device);
void ll__cast_video_push(const unsigned char *data, size_t len);
void ll__cast_video_stop(void);

#endif
