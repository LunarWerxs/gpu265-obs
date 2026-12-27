/* GPU265 for OBS Studio: records H.265 with the GPU265 library, on the graphics card.
 * Copyright (C) 2026 LunarWerx LLC
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * As a special exception, LunarWerx LLC permits this add-on to load and work with the GPU265 library, which is not free
 * software and is not part of this add-on.
 *
 * The library (gpu265.dll or libgpu265.so) is loaded at run time from the add-on's own folder. Without it, or without a card
 * that can do it, the add-on says so in OBS's log and offers no encoder. */
#include <obs-module.h>
#include <obs-hevc.h>
#include <util/dstr.h>
#include <util/platform.h>

#include "gpu265.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("gpu265-obs", "en-US")
OBS_MODULE_AUTHOR("LunarWerx LLC")
MODULE_EXPORT const char* obs_module_name(void) { return "GPU265"; }
MODULE_EXPORT const char* obs_module_description(void) { return "Records H.265 with GPU265, on the graphics card"; }

#define LOG(level, format, ...) blog(level, "[gpu265] " format, ##__VA_ARGS__)
#ifdef _WIN32
#define LIBRARY "gpu265.dll"
#else
#define LIBRARY "libgpu265.so"
#endif

static struct {
    const char* (*version)(void);
    int (*check)(int, char*, size_t);
    void (*defaults)(gpu265_settings*, size_t);
    gpu265_encoder* (*open)(const gpu265_settings*, char*, size_t);
    int (*headers)(gpu265_encoder*, const uint8_t**, size_t*);
    int (*send)(gpu265_encoder*, const gpu265_picture*);
    int (*receive)(gpu265_encoder*, gpu265_packet*);
    const char* (*error)(gpu265_encoder*);
    void (*close)(gpu265_encoder*);
} lib;

struct recorder {
    obs_encoder_t* encoder;
    gpu265_encoder* e;
    enum video_format format;
    const uint8_t* headers;
    size_t headers_size;
};

static const char* name(void* unused) {
    UNUSED_PARAMETER(unused);
    return obs_module_text("Name");
}

static bool is_hdr(enum video_colorspace c) { return c == VIDEO_CS_2100_PQ || c == VIDEO_CS_2100_HLG; }

/* What the encoder takes, nearest to what OBS has. */
static enum video_format format_for(enum video_format f, enum video_colorspace c) {
    if (f == VIDEO_FORMAT_P010 || f == VIDEO_FORMAT_I010 || is_hdr(c)) return VIDEO_FORMAT_P010;
    return f == VIDEO_FORMAT_I420 ? VIDEO_FORMAT_I420 : VIDEO_FORMAT_NV12;
}

static void video_info(void* data, struct video_scale_info* info) {
    UNUSED_PARAMETER(data);
    info->format = format_for(info->format, info->colorspace);
}

static void colours(gpu265_settings* s, enum video_colorspace c) {
    switch (c) {
    case VIDEO_CS_601: s->primaries = s->transfer = s->matrix = 6; break;
    case VIDEO_CS_2100_PQ: s->primaries = 9, s->transfer = 16, s->matrix = 9; break;
    case VIDEO_CS_2100_HLG: s->primaries = 9, s->transfer = 18, s->matrix = 9; break;
    case VIDEO_CS_SRGB: s->primaries = 1, s->transfer = 13, s->matrix = 1; break;
    default: s->primaries = s->transfer = s->matrix = 1; break;
    }
    s->chroma_location = is_hdr(c) ? 2 : 0;
    if (c == VIDEO_CS_2100_PQ) { /* a Display P3 screen as bright as OBS was told */
        static const uint16_t p3[8] = {13250, 34500, 7500, 3000, 34000, 16000, 15635, 16450};
        const int peak = (int)obs_get_video_hdr_nominal_peak_level();
        memcpy(s->mastering_xy, p3, sizeof p3);
        s->has_mastering = 1;
        s->mastering_max = (uint32_t)peak * 10000;
        s->mastering_min = 0;
        s->max_cll = s->max_fall = peak;
    }
}

static void destroy(void* data) {
    struct recorder* r = data;
    if (!r) return;
    lib.close(r->e);
    bfree(r);
}

static void* create(obs_data_t* settings, obs_encoder_t* encoder) {
    const struct video_output_info* v = video_output_get_info(obs_encoder_video(encoder));
    const char* preset = obs_data_get_string(settings, "preset");
    const int seconds = (int)obs_data_get_int(settings, "keyint_sec");
    char why[256];
    gpu265_settings s;
    struct recorder* r;

    if (v->range == VIDEO_RANGE_FULL) { /* GPU265 writes limited range, and OBS would label the file full */
        obs_encoder_set_last_error(encoder, obs_module_text("FullRange"));
        LOG(LOG_WARNING, "not started: the colour range is Full");
        return NULL;
    }
    lib.defaults(&s, sizeof s);
    s.width = (int)obs_encoder_get_width(encoder);
    s.height = (int)obs_encoder_get_height(encoder);
    s.fps_num = (int)v->fps_num;
    s.fps_den = (int)v->fps_den;
    s.crf = (double)obs_data_get_int(settings, "crf");
    s.preset = strcmp(preset, "small") == 0 ? GPU265_SMALL : strcmp(preset, "fast") == 0 ? GPU265_FAST : GPU265_FASTER;
    s.shared_card = 1; /* OBS itself, the game and maybe a second recording are on the card too */
    if (seconds > 0) s.keyint = (int)((int64_t)seconds * v->fps_num / v->fps_den);
    if (s.keyint < 1) s.keyint = 1;
    colours(&s, v->colorspace);

    r = bzalloc(sizeof *r);
    r->encoder = encoder;
    r->format = format_for(v->format, v->colorspace);
    r->e = lib.open(&s, why, sizeof why);
    if (!r->e) {
        LOG(LOG_WARNING, "not started: %s", why);
        obs_encoder_set_last_error(encoder, why);
        bfree(r);
        return NULL;
    }
    lib.headers(r->e, &r->headers, &r->headers_size);
    LOG(LOG_INFO, "%s, %d x %d, %d/%d frames a second, preset %s, crf %d, key picture every %d, %s", lib.version(), s.width, s.height, s.fps_num, s.fps_den, preset,
        (int)s.crf, s.keyint, r->format == VIDEO_FORMAT_P010 ? "10-bit" : "8-bit");
    return r;
}

static bool encode(void* data, struct encoder_frame* frame, struct encoder_packet* packet, bool* received) {
    struct recorder* r = data;
    gpu265_picture p = {0};
    gpu265_packet out = {0};
    int got;

    p.format = r->format == VIDEO_FORMAT_P010 ? GPU265_P010 : r->format == VIDEO_FORMAT_I420 ? GPU265_I420 : GPU265_NV12;
    for (int i = 0; i < 3; ++i) {
        p.plane[i] = frame->data[i];
        p.stride[i] = (ptrdiff_t)frame->linesize[i];
    }
    p.pts = frame->pts;
    *received = false;
    got = lib.send(r->e, &p);
    if (got == GPU265_OK) got = lib.receive(r->e, &out); /* OBS takes one packet for each picture */
    if (got == GPU265_AGAIN) return true;
    if (got != GPU265_OK) {
        LOG(LOG_WARNING, "stopped: %s", lib.error(r->e));
        obs_encoder_set_last_error(r->encoder, lib.error(r->e));
        return false;
    }
    /* OBS puts the headers into the file itself (extra_data) */
    if (out.key && out.size > r->headers_size && !memcmp(out.data, r->headers, r->headers_size)) {
        out.data += r->headers_size;
        out.size -= r->headers_size;
    }
    packet->data = (uint8_t*)out.data;
    packet->size = out.size;
    packet->pts = out.pts;
    packet->dts = out.dts;
    packet->type = OBS_ENCODER_VIDEO;
    packet->keyframe = out.key != 0;
    packet->priority = obs_parse_hevc_packet_priority(packet);
    *received = true;
    return true;
}

static bool extra_data(void* data, uint8_t** extra, size_t* size) {
    struct recorder* r = data;
    *extra = (uint8_t*)r->headers;
    *size = r->headers_size;
    return true;
}

static void defaults(obs_data_t* settings) {
    obs_data_set_default_string(settings, "preset", "faster");
    obs_data_set_default_int(settings, "crf", 20);
    obs_data_set_default_int(settings, "keyint_sec", 0);
}

static obs_properties_t* properties(void* unused) {
    obs_properties_t* all = obs_properties_create();
    obs_property_t* p;
    UNUSED_PARAMETER(unused);
    p = obs_properties_add_int_slider(all, "crf", obs_module_text("Quality"), 1, 51, 1);
    obs_property_set_long_description(p, obs_module_text("Quality.Help"));
    p = obs_properties_add_list(all, "preset", obs_module_text("Preset"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(p, obs_module_text("Preset.Faster"), "faster");
    obs_property_list_add_string(p, obs_module_text("Preset.Fast"), "fast");
    obs_property_list_add_string(p, obs_module_text("Preset.Small"), "small");
    p = obs_properties_add_int(all, "keyint_sec", obs_module_text("KeyframeSeconds"), 0, 20, 1);
    obs_property_int_set_suffix(p, " s");
    obs_properties_add_text(all, "note", obs_module_text("Note"), OBS_TEXT_INFO);
    return all;
}

/* The library from the folder this add-on is in; false: why says what is wrong. */
static bool load(struct dstr* why) {
    struct dstr path = {0};
    const char* self = obs_get_module_binary_path(obs_current_module());
    const char* slash = strrchr(self, '/');
    char text[256];
    void* m;
#ifdef _WIN32
    const char* back = strrchr(self, '\\');
    if (back && (!slash || back > slash)) slash = back;
#endif
    dstr_ncopy(&path, self, slash ? (size_t)(slash - self) + 1 : 0);
    dstr_cat(&path, LIBRARY);
    if (!os_file_exists(path.array)) {
        dstr_printf(why, "%s is missing: get the GPU265 library from github.com/LunarWerxs/GPU265 and put it at %s", LIBRARY, path.array);
        dstr_free(&path);
        return false;
    }
    m = os_dlopen(path.array); /* never unloaded: the library stays once it is used */
    dstr_free(&path);
    if (!m) {
        dstr_copy(why, LIBRARY " cannot be loaded");
        return false;
    }
#define GET(call)                                                     \
    *(void**)&lib.call = os_dlsym(m, "gpu265_" #call);                \
    if (!lib.call) {                                                  \
        dstr_copy(why, LIBRARY " is not the GPU265 library");         \
        return false;                                                 \
    }
    GET(version)
    GET(check)
    GET(defaults)
    GET(open)
    GET(headers)
    GET(send)
    GET(receive)
    GET(error)
    GET(close)
#undef GET
    if (lib.check(0, text, sizeof text) != GPU265_OK) {
        dstr_copy(why, text);
        return false;
    }
    return true;
}

bool obs_module_load(void) {
    struct dstr why = {0};
    struct obs_encoder_info info = {0};
    if (!load(&why)) {
        LOG(LOG_WARNING, "no encoder: %s", why.array);
        dstr_free(&why);
        return true; /* loaded, with nothing to offer */
    }
    info.id = "gpu265_hevc";
    info.type = OBS_ENCODER_VIDEO;
    info.codec = "hevc";
    info.get_name = name;
    info.create = create;
    info.destroy = destroy;
    info.encode = encode;
    info.get_defaults = defaults;
    info.get_properties = properties;
    info.get_extra_data = extra_data;
    info.get_video_info = video_info;
    obs_register_encoder(&info);
    LOG(LOG_INFO, "GPU265 %s is ready", lib.version());
    return true;
}
