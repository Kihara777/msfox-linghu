/* SPDX-License-Identifier: LicenseRef-MITNC-1.1
 * LinghuCast 的视频解码输出：appsrc → tsdemux → decodebin → videoconvert → v4l2sink。
 * 目标设备默认 /dev/video10（v4l2loopback，见 nixos/system/linghucast.nix），
 * $LINGHU_CAST_V4L2 可覆盖。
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

static GstElement *g_pipeline;
static GstElement *g_appsrc;
static GMainLoop *g_main_loop;
static GThread *g_gst_thread;
static pthread_mutex_t g_video_lock = PTHREAD_MUTEX_INITIALIZER;

static gboolean on_bus_message(GstBus *bus, GstMessage *msg, gpointer data)
{
  (void)bus;
  (void)data;
  if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
    GError *err = NULL;
    gchar *dbg = NULL;
    gst_message_parse_error(msg, &err, &dbg);
    fprintf(stderr, "[cast_video] error: %s (%s)\n", err ? err->message : "?",
            dbg ? dbg : "");
    g_clear_error(&err);
    g_free(dbg);
  }
  return TRUE;
}

static gpointer gst_loop_thread(gpointer data)
{
  (void)data;
  g_main_loop_run(g_main_loop);
  return NULL;
}

int ll__cast_video_start(const char *device)
{
  pthread_mutex_lock(&g_video_lock);
  if (g_pipeline) {
    pthread_mutex_unlock(&g_video_lock);
    return LL_OK;
  }
#ifdef GST_PLUGIN_PATH
  setenv("GST_PLUGIN_SYSTEM_PATH_1_0", GST_PLUGIN_PATH, 1);
#endif
  if (!gst_is_initialized()) gst_init(NULL, NULL);
  char desc[512];
  snprintf(desc, sizeof desc,
           "appsrc name=src is-live=true format=time "
           "caps=video/mpegts,systemstream=true,packetsize=188 ! "
           "tsdemux ! decodebin ! videoconvert ! videoscale ! "
           "v4l2sink device=%s sync=false",
           device ? device : "/dev/video10");
  GError *err = NULL;
  g_pipeline = gst_parse_launch(desc, &err);
  if (!g_pipeline || err) {
    fprintf(stderr, "[cast_video] parse: %s\n", err ? err->message : "?");
    g_clear_error(&err);
    if (g_pipeline) gst_object_unref(g_pipeline);
    g_pipeline = NULL;
    pthread_mutex_unlock(&g_video_lock);
    return LL_ERR_INTERNAL;
  }
  g_appsrc = gst_bin_get_by_name(GST_BIN(g_pipeline), "src");
  GstBus *bus = gst_element_get_bus(g_pipeline);
  gst_bus_add_watch(bus, on_bus_message, NULL);
  gst_object_unref(bus);
  gst_element_set_state(g_pipeline, GST_STATE_PLAYING);
  g_main_loop = g_main_loop_new(NULL, FALSE);
  g_gst_thread = g_thread_new("cast-gst", gst_loop_thread, NULL);
  pthread_mutex_unlock(&g_video_lock);
  return LL_OK;
}

void ll__cast_video_push(const unsigned char *data, size_t len)
{
  pthread_mutex_lock(&g_video_lock);
  if (g_appsrc && len) {
    GstBuffer *buf = gst_buffer_new_allocate(NULL, len, NULL);
    if (buf) {
      gst_buffer_fill(buf, 0, data, len);
      gst_app_src_push_buffer(GST_APP_SRC(g_appsrc), buf);
    }
  }
  pthread_mutex_unlock(&g_video_lock);
}

void ll__cast_video_stop(void)
{
  pthread_mutex_lock(&g_video_lock);
  if (g_main_loop) {
    g_main_loop_quit(g_main_loop);
  }
  if (g_gst_thread) {
    g_thread_join(g_gst_thread);
    g_gst_thread = NULL;
  }
  if (g_main_loop) {
    g_main_loop_unref(g_main_loop);
    g_main_loop = NULL;
  }
  if (g_pipeline) {
    gst_element_set_state(g_pipeline, GST_STATE_NULL);
    gst_object_unref(g_pipeline);
    g_pipeline = NULL;
  }
  if (g_appsrc) {
    gst_object_unref(g_appsrc);
    g_appsrc = NULL;
  }
  pthread_mutex_unlock(&g_video_lock);
}
