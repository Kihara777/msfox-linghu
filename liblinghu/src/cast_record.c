/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * LinghuCast 录制转码：appsrc(MPEG-TS) → tsdemux → decodebin → videoconvert →
 * x264enc / x265enc → h264parse / h265parse → mpegtsmux → filesink。
 * 只在 codec 非空（h264/hevc）时用；空 codec 走 cast.c 的 TS 直录。
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gst/gst.h>
#include <gst/app/gstappsrc.h>

#include "linghu.h"
#include "linghu_internal.h"

static GstElement *r_pipeline;
static GstElement *r_appsrc;
static GMainLoop *r_loop;
static GThread *r_thread;
static volatile int r_eos;
static pthread_mutex_t r_lock = PTHREAD_MUTEX_INITIALIZER;

static gboolean r_bus_msg(GstBus *bus, GstMessage *msg, gpointer data)
{
  (void)bus;
  (void)data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL;
    gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    fprintf(stderr, "[cast_record] error: %s (%s)\n", err ? err->message : "?",
            dbg ? dbg : "");
    g_clear_error(&err);
    g_free(dbg);
  } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
    r_eos = 1;
  }
  return TRUE;
}

static gpointer r_loop_thread(gpointer data)
{
  (void)data;
  g_main_loop_run(r_loop);
  return NULL;
}

int ll__cast_record_open(const char *path, const char *codec)
{
  if (!path || !*path) return LL_ERR_INVAL;
  pthread_mutex_lock(&r_lock);
  if (r_pipeline) { pthread_mutex_unlock(&r_lock); return LL_ERR_BUSY; }
#ifdef GST_PLUGIN_PATH
  setenv("GST_PLUGIN_SYSTEM_PATH_1_0", GST_PLUGIN_PATH, 1);
#endif
  if (!gst_is_initialized()) gst_init(NULL, NULL);
  const int hevc = codec && strcmp(codec, "hevc") == 0;
  char desc[768];
  snprintf(desc, sizeof desc,
           "appsrc name=src is-live=true format=time "
           "caps=video/mpegts,systemstream=true,packetsize=188 ! "
           "tsdemux ! decodebin ! videoconvert ! videoscale ! %s ! "
           "mpegtsmux ! filesink name=sink async=false",
           hevc ? "x265enc tune=zerolatency speed-preset=veryfast ! h265parse"
                : "x264enc tune=zerolatency speed-preset=veryfast ! h264parse");
  GError *err = NULL;
  r_pipeline = gst_parse_launch(desc, &err);
  if (!r_pipeline || err) {
    fprintf(stderr, "[cast_record] parse: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (r_pipeline) gst_object_unref(r_pipeline);
    r_pipeline = NULL;
    pthread_mutex_unlock(&r_lock);
    return LL_ERR_INTERNAL;
  }
  GstElement *sink = gst_bin_get_by_name(GST_BIN(r_pipeline), "sink");
  if (sink) { g_object_set(sink, "location", path, NULL); gst_object_unref(sink); }
  r_appsrc = gst_bin_get_by_name(GST_BIN(r_pipeline), "src");
  GstBus *bus = gst_element_get_bus(r_pipeline);
  gst_bus_add_watch(bus, r_bus_msg, NULL);
  gst_object_unref(bus);
  r_eos = 0;
  gst_element_set_state(r_pipeline, GST_STATE_PLAYING);
  r_loop = g_main_loop_new(NULL, FALSE);
  r_thread = g_thread_new("cast-rec", r_loop_thread, NULL);
  pthread_mutex_unlock(&r_lock);
  return LL_OK;
}

void ll__cast_record_push(const unsigned char *data, size_t len)
{
  pthread_mutex_lock(&r_lock);
  if (r_appsrc && len) {
    GstBuffer *buf = gst_buffer_new_allocate(NULL, len, NULL);
    if (buf) {
      gst_buffer_fill(buf, 0, data, len);
      gst_app_src_push_buffer(GST_APP_SRC(r_appsrc), buf);
    }
  }
  pthread_mutex_unlock(&r_lock);
}

void ll__cast_record_close(void)
{
  if (!r_pipeline) return;
  pthread_mutex_lock(&r_lock);
  if (r_appsrc) gst_app_src_end_of_stream(GST_APP_SRC(r_appsrc));
  pthread_mutex_unlock(&r_lock);
  for (int i = 0; i < 150 && !r_eos; i++) g_usleep(10000); /* 最多等 1.5s 让 muxer 写完 */
  pthread_mutex_lock(&r_lock);
  if (r_loop) g_main_loop_quit(r_loop);
  if (r_thread) { g_thread_join(r_thread); r_thread = NULL; }
  if (r_loop) { g_main_loop_unref(r_loop); r_loop = NULL; }
  if (r_pipeline) {
    gst_element_set_state(r_pipeline, GST_STATE_NULL);
    gst_object_unref(r_pipeline);
    r_pipeline = NULL;
  }
  if (r_appsrc) { gst_object_unref(r_appsrc); r_appsrc = NULL; }
  pthread_mutex_unlock(&r_lock);
}
