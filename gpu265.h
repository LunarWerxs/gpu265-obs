/* GPU265: the GPU-native H.265 encoder, as a library for other programs. Plain C.
 *
 *   gpu265_settings s;
 *   gpu265_defaults(&s, sizeof s);
 *   s.width = 1920; s.height = 1080; s.fps_num = 24; s.fps_den = 1;
 *   gpu265_encoder* e = gpu265_open(&s, why, sizeof why);      NULL: why says what is wrong
 *   for every picture, in the order it is shown:
 *       gpu265_send(e, &picture);
 *       while (gpu265_receive(e, &packet) == GPU265_OK) write the packet;
 *   gpu265_send(e, NULL);                                      the end
 *   while (gpu265_receive(e, &packet) == GPU265_OK) write the packet;
 *   gpu265_close(e);
 *
 * It needs an NVIDIA GTX 16 or RTX 20 series card or newer, and its driver. Without them the library still loads, and
 * gpu265_check says what is missing.
 *
 * Threads: each encoder works on threads of its own and leaves the calling thread's CUDA state alone. Send and receive may
 * be called from two different threads; nothing else on one encoder may run at the same time.
 * Several encoders may be open at once if each has shared_card 1 and all have the same preset; gpu265_open refuses the rest.
 * Once an encoder was opened, the library stays loaded until the program ends.
 *
 * This header file alone may be copied, changed and given out by anyone, for any purpose, without conditions. The library
 * itself is under LICENSE.txt.
 * Copyright (c) 2026 LunarWerx LLC */
#ifndef GPU265_H
#define GPU265_H

#include <stddef.h>
#include <stdint.h>

#if defined(GPU265_BUILD) && defined(_WIN32)
#define GPU265_API __declspec(dllexport)
#elif defined(GPU265_BUILD)
#define GPU265_API __attribute__((visibility("default")))
#elif defined(_WIN32)
#define GPU265_API __declspec(dllimport)
#else
#define GPU265_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gpu265_encoder gpu265_encoder;

/* What the functions answer. */
#define GPU265_OK 0
#define GPU265_AGAIN 1  /* receive: no packet is ready yet, send more pictures */
#define GPU265_END 2    /* receive: that was the last one */
#define GPU265_ERROR -1 /* gpu265_error says why; the encoder can only be closed */

/* gpu265_settings.preset */
#define GPU265_FASTER 0
#define GPU265_FAST 1
#define GPU265_SMALL 2 /* the smallest files, about half the speed of fast */

/* gpu265_picture.format: 4:2:0, 8 or 10 bits a sample. The stream is always 10-bit (Main 10). */
#define GPU265_I420 0   /* 8-bit, three planes: Y, U, V */
#define GPU265_NV12 1   /* 8-bit, two planes: Y, then U and V taking turns */
#define GPU265_I420_10 2 /* 10-bit in 16-bit little-endian words, value in the low bits (ffmpeg's yuv420p10le) */
#define GPU265_P010 3   /* 10-bit in 16-bit little-endian words, value in the high bits, two planes */

typedef struct gpu265_settings {
    uint32_t size;        /* set by gpu265_defaults */
    int32_t card;         /* 0: the first card */
    int32_t preset;       /* GPU265_FAST */
    int32_t shared_card;  /* 1: for more than one encode at a time on the card, in this program or others. A little slower */
    int32_t width, height; /* even, from 64 x 64 to 8192 x 8192 */
    int32_t fps_num, fps_den; /* the frame rate, written into the stream */
    double crf;           /* 22. Quality, 0 to 51: lower is better and larger. Below 0: qp is used instead */
    int32_t qp;           /* a fixed quantiser, 0 to 51 */
    int32_t keyint;       /* 250: the most pictures from one key picture to the next */
    int32_t min_keyint;   /* 0: chosen by the encoder */
    int32_t bframes;      /* 4: 0 to 4 */
    int32_t refs;         /* 3: 1 to 3 */
    /* What players need to know. The pictures are limited range ("TV"). */
    int32_t signal_info;  /* 1; 0: none of what follows is written, nor the frame rate */
    int32_t primaries, transfer, matrix; /* H.273 numbers; 2 = not known, 1 = BT.709, 9/16/9 = HDR10 */
    int32_t chroma_location; /* -1 = not known, 0 = left, 2 = top left */
    int32_t sar_num, sar_den; /* the shape of a sample, 1:1 */
    int32_t has_mastering; /* 1: HDR10 mastering display, the next three */
    uint16_t mastering_xy[8]; /* green x y, blue x y, red x y, white x y, in 1/50000 */
    uint32_t mastering_max, mastering_min; /* in 1/10000 candela a square metre */
    int32_t max_cll, max_fall; /* 0 = not known */
} gpu265_settings;

typedef struct gpu265_picture {
    int32_t format;
    const void* plane[3];
    ptrdiff_t stride[3]; /* bytes from one line to the next */
    int64_t pts;         /* when it is shown, in any unit: each later than the one before */
} gpu265_picture;

typedef struct gpu265_packet {
    const uint8_t* data; /* one coded picture, Annex B; stays valid until the next receive or close */
    size_t size;
    int64_t pts;         /* its picture's */
    int64_t dts;         /* when to decode it, same unit: rises, never later than pts, may begin below the first pts */
    int32_t key;         /* 1: playing can start here. The stream's headers come before its picture */
    int32_t type;        /* 'I', 'P', 'B' (others refer to it) or 'b' */
    int32_t qp;          /* its quantiser */
} gpu265_packet;

/* "1.2.0 Ultraviolet" */
GPU265_API const char* gpu265_version(void);

/* GPU265_OK when the card can encode, else GPU265_ERROR with the reason in why (may be NULL). */
GPU265_API int gpu265_check(int card, char* why, size_t why_size);

/* Fills the settings. size is sizeof(gpu265_settings), so that a program built today works with a later library. */
GPU265_API void gpu265_defaults(gpu265_settings* s, size_t size);

/* Takes a fraction of a second. NULL: why (may be NULL) says what is wrong. */
GPU265_API gpu265_encoder* gpu265_open(const gpu265_settings* s, char* why, size_t why_size);

/* The stream's headers (VPS, SPS, PPS), Annex B, for containers that want them before the first packet. Valid until close. */
GPU265_API int gpu265_headers(gpu265_encoder* e, const uint8_t** data, size_t* size);

/* Copies the next picture in; NULL: there are no more. Waits while the encoder has enough pictures waiting. */
GPU265_API int gpu265_send(gpu265_encoder* e, const gpu265_picture* p);

/* The next packet, in decoding order. After gpu265_send(e, NULL) it waits for each until GPU265_END. The first packet
 * comes after about twenty pictures: the encoder looks ahead. */
GPU265_API int gpu265_receive(gpu265_encoder* e, gpu265_packet* p);

/* What went wrong; empty when nothing did. Valid until the next call on e. */
GPU265_API const char* gpu265_error(gpu265_encoder* e);

/* May be called at any time, also with work under way. NULL is fine. */
GPU265_API void gpu265_close(gpu265_encoder* e);

#ifdef __cplusplus
}
#endif
#endif
