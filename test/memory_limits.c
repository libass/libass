/*
 * Copyright (C) 2026 libass contributors
 *
 * This file is part of libass.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ass.h"

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            fprintf(stderr, "%s:%d: check failed: %s\n",                       \
                    __FILE__, __LINE__, #expr);                                \
            abort();                                                           \
        }                                                                      \
    } while (0)

#define TEST_WIDTH 512
#define TEST_HEIGHT 512
#define MIB (1024u * 1024u)

typedef struct {
    int limit_warnings;
} MsgState;

static void msg_cb(int level, const char *fmt, va_list va, void *data)
{
    MsgState *state = data;
    char buf[256];
    vsnprintf(buf, sizeof(buf), fmt, va);
    if (level <= 2 && strstr(buf, "Per-frame memory limit"))
        state->limit_warnings++;
}

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t) (v >> 8);
    p[1] = (uint8_t) v;
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t) (v >> 24);
    p[1] = (uint8_t) (v >> 16);
    p[2] = (uint8_t) (v >> 8);
    p[3] = (uint8_t) v;
}

static uint32_t ttf_checksum(const uint8_t *data, size_t len)
{
    uint32_t sum = 0;
    size_t i = 0;
    for (; i + 3 < len; i += 4)
        sum += ((uint32_t) data[i] << 24) | ((uint32_t) data[i + 1] << 16) |
               ((uint32_t) data[i + 2] << 8) | data[i + 3];
    if (i < len) {
        uint32_t tail = 0;
        for (size_t j = 0; i + j < len; j++)
            tail |= (uint32_t) data[i + j] << (24 - 8 * j);
        sum += tail;
    }
    return sum;
}

/*
 * Build a minimal valid TrueType font in memory with family "MemLimitTest"
 * and a single square glyph for 'A' (U+0041), so tests need no system fonts.
 */
static uint8_t *build_minimal_ttf(size_t *out_size)
{
    /* Table payloads */
    uint8_t cmap[44] = {0};
    put_be16(cmap + 0, 0);   /* version */
    put_be16(cmap + 2, 1);   /* numTables */
    put_be16(cmap + 4, 3);   /* platformID = Windows */
    put_be16(cmap + 6, 1);   /* encodingID = Unicode BMP */
    put_be32(cmap + 8, 12);  /* offset */
    put_be16(cmap + 12, 4);  /* format 4 */
    put_be16(cmap + 14, 32); /* length */
    put_be16(cmap + 16, 0);  /* language */
    put_be16(cmap + 18, 4);  /* segCountX2 = 2 * 2 */
    put_be16(cmap + 20, 4);  /* searchRange */
    put_be16(cmap + 22, 1);  /* entrySelector */
    put_be16(cmap + 24, 0);  /* rangeShift */
    put_be16(cmap + 26, 'A');
    put_be16(cmap + 28, 0xFFFF);
    put_be16(cmap + 30, 0);  /* reservedPad */
    put_be16(cmap + 32, 'A');
    put_be16(cmap + 34, 0xFFFF);
    put_be16(cmap + 36, (uint16_t) (1 - 'A')); /* idDelta: 'A' -> gid 1 */
    put_be16(cmap + 38, 1);                    /* 0xFFFF -> gid 0 */
    put_be16(cmap + 40, 0);
    put_be16(cmap + 42, 0);

    /* glyf: gid 0 empty, gid 1 is a 4-point square (0,0)-(800,800) */
    uint8_t glyf[34] = {0};
    put_be16(glyf + 0, 1);    /* numberOfContours */
    put_be16(glyf + 2, 0);    /* xMin */
    put_be16(glyf + 4, 0);    /* yMin */
    put_be16(glyf + 6, 800);  /* xMax */
    put_be16(glyf + 8, 800);  /* yMax */
    put_be16(glyf + 10, 3);   /* endPtsOfContours[0] = 3 */
    put_be16(glyf + 12, 0);   /* instructionLength */
    /* flags: all 4 points on-curve, 16-bit deltas */
    glyf[14] = 1;
    glyf[15] = 1;
    glyf[16] = 1;
    glyf[17] = 1;
    /* x deltas: 0, +800, 0, -800 */
    put_be16(glyf + 18, 0);
    put_be16(glyf + 20, 800);
    put_be16(glyf + 22, 0);
    put_be16(glyf + 24, (uint16_t) -800);
    /* y deltas: 0, 0, +800, 0 */
    put_be16(glyf + 26, 0);
    put_be16(glyf + 28, 0);
    put_be16(glyf + 30, 800);
    put_be16(glyf + 32, 0);

    uint8_t head[54] = {0};
    put_be32(head + 0, 0x00010000);  /* version */
    put_be32(head + 4, 0x00010000);  /* fontRevision */
    put_be32(head + 12, 0x5F0F3CF5); /* magicNumber */
    put_be16(head + 16, 0x000B);     /* flags */
    put_be16(head + 18, 1000);       /* unitsPerEm */
    put_be16(head + 36, 0);          /* xMin */
    put_be16(head + 38, 0);          /* yMin */
    put_be16(head + 40, 800);        /* xMax */
    put_be16(head + 42, 800);        /* yMax */
    put_be16(head + 46, 8);          /* lowestRecPPEM */
    put_be16(head + 48, 2);          /* fontDirectionHint */
    put_be16(head + 50, 0);          /* indexToLocFormat = short */

    uint8_t hhea[36] = {0};
    put_be32(hhea + 0, 0x00010000);
    put_be16(hhea + 4, 800);         /* ascender */
    put_be16(hhea + 6, (uint16_t) -200); /* descender */
    put_be16(hhea + 10, 800);        /* advanceWidthMax */
    put_be16(hhea + 18, 1);          /* caretSlopeRise */
    put_be16(hhea + 34, 2);          /* numberOfHMetrics */

    uint8_t hmtx[8] = {0};
    put_be16(hmtx + 0, 800);
    put_be16(hmtx + 4, 800);

    uint8_t loca[6] = {0};
    put_be16(loca + 0, 0);
    put_be16(loca + 2, 0);
    put_be16(loca + 4, sizeof(glyf) / 2);

    uint8_t maxp[32] = {0};
    put_be32(maxp + 0, 0x00010000);
    put_be16(maxp + 4, 2); /* numGlyphs */
    put_be16(maxp + 6, 4); /* maxPoints */
    put_be16(maxp + 8, 1); /* maxContours */

    /* name table: family "MemLimitTest", subfamily "Regular" */
    static const char family[] = "MemLimitTest";
    static const char subfam[] = "Regular";
    size_t fam_u16 = (sizeof(family) - 1) * 2;
    size_t sub_u16 = (sizeof(subfam) - 1) * 2;
    uint8_t name[6 + 3 * 12 + 64] = {0};
    size_t name_str_off = 6 + 3 * 12;
    put_be16(name + 0, 0);
    put_be16(name + 2, 3); /* count */
    put_be16(name + 4, (uint16_t) name_str_off);
    /* record 0: family (nameID 1) */
    put_be16(name + 6 + 0, 3);
    put_be16(name + 6 + 2, 1);
    put_be16(name + 6 + 4, 0x0409);
    put_be16(name + 6 + 6, 1);
    put_be16(name + 6 + 8, (uint16_t) fam_u16);
    put_be16(name + 6 + 10, 0);
    /* record 1: subfamily (nameID 2) */
    put_be16(name + 18 + 0, 3);
    put_be16(name + 18 + 2, 1);
    put_be16(name + 18 + 4, 0x0409);
    put_be16(name + 18 + 6, 2);
    put_be16(name + 18 + 8, (uint16_t) sub_u16);
    put_be16(name + 18 + 10, (uint16_t) fam_u16);
    /* record 2: full name (nameID 4) */
    put_be16(name + 30 + 0, 3);
    put_be16(name + 30 + 2, 1);
    put_be16(name + 30 + 4, 0x0409);
    put_be16(name + 30 + 6, 4);
    put_be16(name + 30 + 8, (uint16_t) fam_u16);
    put_be16(name + 30 + 10, 0);
    for (size_t i = 0; i < sizeof(family) - 1; i++)
        put_be16(name + name_str_off + i * 2, (uint8_t) family[i]);
    for (size_t i = 0; i < sizeof(subfam) - 1; i++)
        put_be16(name + name_str_off + fam_u16 + i * 2, (uint8_t) subfam[i]);
    size_t name_len = name_str_off + fam_u16 + sub_u16;

    uint8_t os2[78] = {0};
    put_be16(os2 + 0, 1);   /* version */
    put_be16(os2 + 4, 400); /* usWeightClass */
    put_be16(os2 + 6, 5);   /* usWidthClass */
    put_be16(os2 + 62, 0x0040); /* fsSelection = REGULAR */
    put_be16(os2 + 64, 'A');
    put_be16(os2 + 66, 'A');
    put_be16(os2 + 68, 800);
    put_be16(os2 + 70, (uint16_t) -200);
    put_be16(os2 + 74, 800);
    put_be16(os2 + 76, 200);

    uint8_t post[32] = {0};
    put_be32(post + 0, 0x00030000); /* format 3.0 */

    struct {
        const char *tag;
        const uint8_t *data;
        size_t len;
    } tables[] = {
        { "OS/2", os2, sizeof(os2) },
        { "cmap", cmap, sizeof(cmap) },
        { "glyf", glyf, sizeof(glyf) },
        { "head", head, sizeof(head) },
        { "hhea", hhea, sizeof(hhea) },
        { "hmtx", hmtx, sizeof(hmtx) },
        { "loca", loca, sizeof(loca) },
        { "maxp", maxp, sizeof(maxp) },
        { "name", name, name_len },
        { "post", post, sizeof(post) },
    };
    const size_t n_tables = sizeof(tables) / sizeof(tables[0]);
    size_t offset = 12 + n_tables * 16;
    size_t total = offset;
    for (size_t i = 0; i < n_tables; i++)
        total += (tables[i].len + 3) & ~(size_t) 3;

    uint8_t *buf = calloc(1, total);
    CHECK(buf != NULL);

    put_be32(buf + 0, 0x00010000);
    put_be16(buf + 4, (uint16_t) n_tables);
    put_be16(buf + 6, 128); /* searchRange */
    put_be16(buf + 8, 3);   /* entrySelector */
    put_be16(buf + 10, (uint16_t) (n_tables * 16 - 128));

    size_t head_off = 0;
    for (size_t i = 0; i < n_tables; i++) {
        uint8_t *rec = buf + 12 + i * 16;
        memcpy(rec, tables[i].tag, 4);
        put_be32(rec + 4, ttf_checksum(tables[i].data, tables[i].len));
        put_be32(rec + 8, (uint32_t) offset);
        put_be32(rec + 12, (uint32_t) tables[i].len);
        memcpy(buf + offset, tables[i].data, tables[i].len);
        if (memcmp(tables[i].tag, "head", 4) == 0)
            head_off = offset;
        offset += (tables[i].len + 3) & ~(size_t) 3;
    }

    uint32_t csum = ttf_checksum(buf, total);
    put_be32(buf + head_off + 8, 0xB1B0AFBAu - csum);

    *out_size = total;
    return buf;
}

typedef struct {
    ASS_Library *lib;
    ASS_Renderer *renderer;
    MsgState msg;
} Env;

static void env_init(Env *env, int w, int h, bool with_font)
{
    memset(env, 0, sizeof(*env));
    env->lib = ass_library_init();
    CHECK(env->lib != NULL);
    ass_set_message_cb(env->lib, msg_cb, &env->msg);
    ass_set_extract_fonts(env->lib, 0);

    if (with_font) {
        size_t font_len = 0;
        uint8_t *font_data = build_minimal_ttf(&font_len);
        ass_add_font(env->lib, "MemLimitTest.ttf", (char *) font_data, (int) font_len);
        free(font_data);
    }

    env->renderer = ass_renderer_init(env->lib);
    CHECK(env->renderer != NULL);
    ass_set_storage_size(env->renderer, w, h);
    ass_set_frame_size(env->renderer, w, h);
    ass_set_fonts(env->renderer, NULL, NULL, ASS_FONTPROVIDER_NONE, NULL, 0);
}

static void env_destroy(Env *env)
{
    ass_renderer_done(env->renderer);
    ass_library_done(env->lib);
}

static const char SCRIPT_HEADER[] =
    "[Script Info]\n"
    "ScriptType: v4.00+\n"
    "PlayResX: 512\n"
    "PlayResY: 512\n"
    "\n"
    "[V4+ Styles]\n"
    "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
    "Style: Default,MemLimitTest,40,&H00FFFFFF,&H000000FF,&H00202020,&H80000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1\n"
    "Style: Box,MemLimitTest,40,&H00FFFFFF,&H000000FF,&H00202020,&H80000000,0,0,0,0,100,100,0,0,4,0,0,7,0,0,0,1\n"
    "\n"
    "[Events]\n"
    "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";

/* Sum visible bytes across unique bitmap buffers in an ASS_Image list. */
static size_t unique_image_bytes(ASS_Image *img)
{
    unsigned char **seen = NULL;
    size_t n_seen = 0, cap_seen = 0;
    size_t total = 0;

    for (ASS_Image *cur = img; cur; cur = cur->next) {
        if (cur->w <= 0 || cur->h <= 0 || !cur->bitmap)
            continue;
        bool dup = false;
        for (size_t i = 0; i < n_seen; i++) {
            if (seen[i] == cur->bitmap) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;
        if (n_seen == cap_seen) {
            cap_seen = cap_seen ? cap_seen * 2 : 64;
            seen = realloc(seen, cap_seen * sizeof(*seen));
            CHECK(seen != NULL);
        }
        seen[n_seen++] = cur->bitmap;
        total += (size_t) cur->w * (size_t) cur->h;
    }
    free(seen);
    return total;
}

static size_t count_images(ASS_Image *img)
{
    size_t count = 0;
    for (ASS_Image *cur = img; cur; cur = cur->next) {
        if (cur->w > 0 && cur->h > 0)
            count++;
    }
    return count;
}

static ASS_Track *read_script(ASS_Library *lib, const char *script)
{
    ASS_Track *track = ass_read_memory(lib, (char *) script, strlen(script), NULL);
    CHECK(track != NULL);
    return track;
}

static char *make_repeated_events(const char *line, size_t count, const char *extra)
{
    size_t line_len = strlen(line);
    size_t extra_len = extra ? strlen(extra) : 0;
    size_t total = sizeof(SCRIPT_HEADER) + count * line_len + extra_len + 1;
    char *buf = malloc(total);
    CHECK(buf != NULL);

    char *p = buf;
    memcpy(p, SCRIPT_HEADER, sizeof(SCRIPT_HEADER) - 1);
    p += sizeof(SCRIPT_HEADER) - 1;
    for (size_t i = 0; i < count; i++) {
        memcpy(p, line, line_len);
        p += line_len;
    }
    if (extra) {
        memcpy(p, extra, extra_len);
        p += extra_len;
    }
    *p = '\0';
    return buf;
}

static void test_default_unlimited(void)
{
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    const char *line =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\clip(m 0 0 l 512 0 512 512 0 512)\\p1}"
        "m 0 0 l 512 0 512 512 0 512\n";
    char *script = make_repeated_events(line, 24, NULL);
    ASS_Track *track = read_script(env.lib, script);

    ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
    size_t bytes = unique_image_bytes(img);
    /* 24 * 512 * 512 = 6 MiB, all drawn when limit is 0 (default) */
    CHECK(bytes >= 6 * MIB);
    CHECK(env.msg.limit_warnings == 0);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_clipped_events_budget(void)
{
    const size_t budget = 4 * MIB;
    const char *tags[] = {
        "clip(m 0 0 l 512 0 512 512 0 512)",
        "iclip(m 0 0 l 8 0 8 8)",
    };

    for (size_t t = 0; t < 2; t++) {
        Env env;
        env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
        ass_set_frame_memory_limit(env.renderer, budget);

        char line[256];
        snprintf(line, sizeof(line),
                 "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
                 "{\\an7\\pos(0,0)\\%s\\p1}m 0 0 l 512 0 512 512 0 512\n",
                 tags[t]);
        char *script = make_repeated_events(line, 40, NULL);
        ASS_Track *track = read_script(env.lib, script);

        ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
        size_t bytes = unique_image_bytes(img);
        CHECK(bytes > budget / 4);
        CHECK(bytes <= budget);
        /* Rate-limited to one warning per frame */
        CHECK(env.msg.limit_warnings == 1);

        ass_free_track(track);
        free(script);
        env_destroy(&env);
    }
}

static void test_clip_without_room_omits_event(void)
{
    const size_t budget = 4 * MIB;
    const char *filler =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\clip(m 0 0 l 512 0 512 512 0 512)\\p1}"
        "m 0 0 l 512 0 512 512 0 512\n";
    const char *red_unclipped =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(10,10)\\1c&H0000FF&\\p1}m 0 0 l 16 0 16 16 0 16\n";
    const char *red_clipped =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(10,10)\\1c&H0000FF&\\clip(m 0 0 l 511 0 511 511 0 511)\\p1}"
        "m 0 0 l 16 0 16 16 0 16\n";

    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* Unclipped small red drawing fits in the headroom left after 40 fillers */
    char *s1 = make_repeated_events(filler, 40, red_unclipped);
    ASS_Track *t1 = read_script(env.lib, s1);
    ASS_Image *img1 = ass_render_frame(env.renderer, t1, 0, NULL);
    size_t reds1 = 0;
    for (ASS_Image *cur = img1; cur; cur = cur->next)
        if (cur->w > 0 && cur->h > 0 && (cur->color >> 8) == 0xFF0000u)
            reds1++;
    CHECK(reds1 > 0);
    ass_free_track(t1);
    free(s1);

    /* With a full-frame vector clip that exceeds the remaining budget, red is omitted */
    char *s2 = make_repeated_events(filler, 40, red_clipped);
    ASS_Track *t2 = read_script(env.lib, s2);
    ASS_Image *img2 = ass_render_frame(env.renderer, t2, 0, NULL);
    size_t reds2 = 0;
    for (ASS_Image *cur = img2; cur; cur = cur->next)
        if (cur->w > 0 && cur->h > 0 && (cur->color >> 8) == 0xFF0000u)
            reds2++;
    CHECK(reds2 == 0);
    ass_free_track(t2);
    free(s2);

    env_destroy(&env);
}

static void test_background_boxes_budget(void)
{
    const size_t budget = 4 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    const char *line =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Box,,0,0,0,,"
        "{\\an7\\pos(0,0)\\p1}m 0 0 l 512 0 512 512 0 512\n";
    char *script = make_repeated_events(line, 40, NULL);
    ASS_Track *track = read_script(env.lib, script);

    ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
    size_t bytes = unique_image_bytes(img);
    CHECK(bytes > budget / 4);
    CHECK(bytes <= budget);
    CHECK(env.msg.limit_warnings == 1);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_blur_scratch_and_extreme_scale(void)
{
    const size_t budget = 8 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* 1600x1600 drawing (~2.5 MiB) fits without blur */
    char *plain = make_repeated_events(
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\p1}m 0 0 l 1600 0 1600 1600 0 1600\n",
        1, NULL);
    ASS_Track *t_plain = read_script(env.lib, plain);
    ASS_Image *img_plain = ass_render_frame(env.renderer, t_plain, 0, NULL);
    CHECK(count_images(img_plain) > 0);
    CHECK(env.msg.limit_warnings == 0);
    ass_free_track(t_plain);
    free(plain);

    /* Same drawing with \blur40 needs > 8 MiB including 4-byte/px scratch buffer */
    char *blurred = make_repeated_events(
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\blur40\\p1}m 0 0 l 1600 0 1600 1600 0 1600\n",
        1, NULL);
    ASS_Track *t_blur = read_script(env.lib, blurred);
    ASS_Image *img_blur = ass_render_frame(env.renderer, t_blur, 0, NULL);
    CHECK(count_images(img_blur) == 0);
    CHECK(env.msg.limit_warnings == 1);
    ass_free_track(t_blur);
    free(blurred);

    /* Extreme PlayRes/LayoutRes scaling with \blur100 must not UB or blow budget */
    static const char extreme[] =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 2\n"
        "LayoutResX: 1\n"
        "LayoutResY: 1\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,MemLimitTest,24,&H00FFFFFF,&H000000FF,&H00202020,&H80000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\blur100\\p1}m 0 0 l 10 0 10 10 0 10\n";
    ASS_Track *t_ext = read_script(env.lib, extreme);
    ASS_Image *img_ext = ass_render_frame(env.renderer, t_ext, 0, NULL);
    CHECK(unique_image_bytes(img_ext) <= budget);
    ass_free_track(t_ext);

    env_destroy(&env);
}

static void test_drawing_token_limit(void)
{
    const size_t budget = 1 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* 50,000 points exceeds the 1 MiB drawing token/outline budget */
    const size_t n_pts = 50000;
    size_t cap = sizeof(SCRIPT_HEADER) + 128 + n_pts * 8;
    char *script = malloc(cap);
    CHECK(script != NULL);
    int pos = snprintf(script, cap,
                       "%sDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\p1}m 0 0 l",
                       SCRIPT_HEADER);
    for (size_t i = 0; i < n_pts; i++)
        pos += snprintf(script + pos, cap - (size_t) pos, " %zu %zu", i % 64, (i / 64) % 64);
    snprintf(script + pos, cap - (size_t) pos, "\n");

    ASS_Track *track = read_script(env.lib, script);
    ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
    CHECK(count_images(img) == 0);
    CHECK(env.msg.limit_warnings == 1);
    ass_free_track(track);
    free(script);

    /* Subsequent ordinary drawing renders cleanly after cache reset */
    char *small = make_repeated_events(
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\p1}m 0 0 l 64 0 64 64 0 64\n",
        1, NULL);
    ASS_Track *t_small = read_script(env.lib, small);
    int changed = 0;
    ASS_Image *img_small = ass_render_frame(env.renderer, t_small, 0, &changed);
    CHECK(count_images(img_small) > 0);
    CHECK(changed == 2);
    ass_free_track(t_small);
    free(small);

    env_destroy(&env);
}

static void test_event_glyph_limit(void)
{
    const size_t budget = 1 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, true);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* 5,000 glyphs exceeds 1 MiB / (2 * sizeof(GlyphInfo)); ordinary event still renders */
    const size_t n_glyphs = 5000;
    const char *ordinary =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\pos(10,10)}A\n";
    size_t cap = sizeof(SCRIPT_HEADER) + 128 + n_glyphs + strlen(ordinary) + 1;
    char *script = malloc(cap);
    CHECK(script != NULL);

    int pos = snprintf(script, cap,
                       "%sDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,",
                       SCRIPT_HEADER);
    memset(script + pos, 'A', n_glyphs);
    pos += (int) n_glyphs;
    snprintf(script + pos, cap - (size_t) pos, "\n%s", ordinary);

    ASS_Track *track = read_script(env.lib, script);
    ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
    CHECK(count_images(img) == 1);
    CHECK(env.msg.limit_warnings == 1);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_cache_reset_and_detect_change(void)
{
    const size_t budget = 4 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    const char *filler =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\clip(m 0 0 l 512 0 512 512 0 512)\\p1}"
        "m 0 0 l 512 0 512 512 0 512\n";
    const char *later =
        "Dialogue: 0,0:00:00.00,0:00:03.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\p1}m 0 0 l 256 0 256 256 0 256\n";
    char *script = make_repeated_events(filler, 40, later);
    ASS_Track *track = read_script(env.lib, script);

    /* Reference bytes from a fresh renderer */
    Env fresh;
    env_init(&fresh, TEST_WIDTH, TEST_HEIGHT, false);
    char *fresh_script = make_repeated_events(later, 1, NULL);
    ASS_Track *fresh_track = read_script(fresh.lib, fresh_script);
    size_t expected_bytes = unique_image_bytes(ass_render_frame(fresh.renderer, fresh_track, 2000, NULL));
    CHECK(expected_bytes >= 256u * 256u);
    ass_free_track(fresh_track);
    free(fresh_script);
    env_destroy(&fresh);

    /* Frame 0 exceeds budget */
    ASS_Image *img0 = ass_render_frame(env.renderer, track, 0, NULL);
    CHECK(count_images(img0) > 0);
    CHECK(env.msg.limit_warnings == 1);

    /* Frame at 2000 ms only has 'later'; must draw cleanly and report detect_change == 2 */
    int changed = 0;
    ASS_Image *img2 = ass_render_frame(env.renderer, track, 2000, &changed);
    CHECK(changed == 2);
    CHECK(unique_image_bytes(img2) == expected_bytes);

    /* Identical frame at 2040 ms reports no change */
    changed = -1;
    ass_render_frame(env.renderer, track, 2040, &changed);
    CHECK(changed == 0);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_font_face_limit(void)
{
    const size_t budget = 16 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, true);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* Helper to build a single event with `count` distinct font weights */
    const int starts[] = { 101, 401 };
    const int counts[] = { 200, 50 };
    for (int round = 0; round < 2; round++) {
        size_t cap = sizeof(SCRIPT_HEADER) + 128 + (size_t) counts[round] * 24;
        char *script = malloc(cap);
        CHECK(script != NULL);
        int pos = snprintf(script, cap,
                           "%sDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,",
                           SCRIPT_HEADER);
        for (int i = 0; i < counts[round]; i++)
            pos += snprintf(script + pos, cap - (size_t) pos,
                            "{\\b%d}A", starts[round] + i);
        snprintf(script + pos, cap - (size_t) pos, "\n");

        ASS_Track *track = read_script(env.lib, script);
        ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
        if (round == 0) {
            CHECK(count_images(img) == 0);
            CHECK(env.msg.limit_warnings == 1);
        } else {
            /* Earlier faces were cleared before this frame, so 50 new weights succeed */
            CHECK(count_images(img) > 0);
        }
        ass_free_track(track);
        free(script);
    }

    env_destroy(&env);
}

static void test_cache_limits_outline_and_metrics(void)
{
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, true);
    ass_set_cache_limits(env.renderer, 64, 4);

    /* Animated border over 20 frames exercises outline, composite, and metrics trimming */
    static const char script[] =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 512\n"
        "PlayResY: 512\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,MemLimitTest,80,&H00FFFFFF,&H000000FF,&H00202020,&H80000000,0,0,0,0,100,100,0,0,1,2,1,7,0,0,0,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\t(0,2000,\\bord12)}AAAA\n";
    ASS_Track *track = read_script(env.lib, script);
    for (int t = 0; t < 2000; t += 100) {
        ASS_Image *img = ass_render_frame(env.renderer, track, t, NULL);
        CHECK(count_images(img) > 0);
    }

    ass_free_track(track);
    env_destroy(&env);
}

static void test_drawing_key_string_limit(void)
{
    const size_t budget = 1 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* A 2 MiB drawing string exceeds the 1 MiB limit before outline_key_move() copies it */
    const size_t pad = 2 * MIB;
    size_t cap = sizeof(SCRIPT_HEADER) + 128 + pad;
    char *script = malloc(cap);
    CHECK(script != NULL);
    int pos = snprintf(script, cap,
                       "%sDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\p1}m 0 0",
                       SCRIPT_HEADER);
    memset(script + pos, ' ', pad);
    pos += (int) pad;
    snprintf(script + pos, cap - (size_t) pos, " l 64 0 64 64 0 64\n");

    ASS_Track *track = read_script(env.lib, script);
    ASS_Image *img = ass_render_frame(env.renderer, track, 0, NULL);
    CHECK(count_images(img) == 0);
    CHECK(env.msg.limit_warnings == 1);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_static_many_fonts_no_change_spam(void)
{
    const size_t budget = 16 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, true);
    ass_set_frame_memory_limit(env.renderer, budget);

    /* 80 distinct weights (> 64, <= 128): static frames must still report detect_change == 0 */
    const int count = 80;
    size_t cap = sizeof(SCRIPT_HEADER) + 128 + (size_t) count * 24;
    char *script = malloc(cap);
    CHECK(script != NULL);
    int pos = snprintf(script, cap,
                       "%sDialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,",
                       SCRIPT_HEADER);
    for (int i = 0; i < count; i++)
        pos += snprintf(script + pos, cap - (size_t) pos, "{\\b%d}A", 101 + i);
    snprintf(script + pos, cap - (size_t) pos, "\n");

    ASS_Track *track = read_script(env.lib, script);
    CHECK(count_images(ass_render_frame(env.renderer, track, 0, NULL)) > 0);
    CHECK(env.msg.limit_warnings == 0);

    int changed = -1;
    CHECK(count_images(ass_render_frame(env.renderer, track, 40, &changed)) > 0);
    CHECK(changed == 0);
    changed = -1;
    CHECK(count_images(ass_render_frame(env.renderer, track, 80, &changed)) > 0);
    CHECK(changed == 0);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

static void test_empty_iclip_survives_prior_over_budget(void)
{
    const size_t budget = 4 * MIB;
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);
    ass_set_frame_memory_limit(env.renderer, budget);

    const char *filler =
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\clip(m 0 0 l 512 0 512 512 0 512)\\p1}"
        "m 0 0 l 512 0 512 512 0 512\n";
    /* Pre-warm a tiny red square with an empty inverse clip, then exhaust budget before it */
    const char *red_empty_iclip =
        "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,"
        "{\\an7\\pos(10,10)\\1c&H0000FF&\\iclip(m 0 0)\\p1}m 0 0 l 16 0 16 16 0 16\n";
    char *s = make_repeated_events(filler, 15, red_empty_iclip);
    ASS_Track *t = read_script(env.lib, s);
    /* Frame at 1500 ms has only red_empty_iclip -> succeeds and caches its 16x16 bitmap */
    ASS_Image *img1 = ass_render_frame(env.renderer, t, 1500, NULL);
    CHECK(count_images(img1) > 0);
    /* Frame at 0 ms runs filler (hits 4 MiB on last fillers) then red_empty_iclip (cached);
       its valid empty \iclip(m 0 0) must not erase the red square */
    ASS_Image *img0 = ass_render_frame(env.renderer, t, 0, NULL);
    size_t reds = 0;
    for (ASS_Image *cur = img0; cur; cur = cur->next)
        if (cur->w > 0 && cur->h > 0 && (cur->color >> 8) == 0xFF0000u)
            reds++;
    CHECK(reds > 0);

    ass_free_track(t);
    free(s);
    env_destroy(&env);
}

static void test_tiny_limit_and_toggling(void)
{
    Env env;
    env_init(&env, TEST_WIDTH, TEST_HEIGHT, false);

    char *script = make_repeated_events(
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,"
        "{\\an7\\pos(0,0)\\p1}m 0 0 l 64 0 64 64 0 64\n",
        1, NULL);
    ASS_Track *track = read_script(env.lib, script);

    /* 1-byte limit rejects cleanly with a warning */
    ass_set_frame_memory_limit(env.renderer, 1);
    CHECK(count_images(ass_render_frame(env.renderer, track, 0, NULL)) == 0);
    CHECK(env.msg.limit_warnings == 1);

    /* Switching back to 0 (unlimited) resets caches from the over-budget frame and renders */
    ass_set_frame_memory_limit(env.renderer, 0);
    int changed = 0;
    CHECK(count_images(ass_render_frame(env.renderer, track, 0, &changed)) > 0);
    CHECK(changed == 2);

    /* Re-enabling a reasonable limit renders normally without warning */
    ass_set_frame_memory_limit(env.renderer, 4 * MIB);
    changed = -1;
    CHECK(count_images(ass_render_frame(env.renderer, track, 0, &changed)) > 0);
    CHECK(changed == 0);
    CHECK(env.msg.limit_warnings == 1);

    ass_free_track(track);
    free(script);
    env_destroy(&env);
}

int main(void)
{
    test_default_unlimited();
    test_clipped_events_budget();
    test_clip_without_room_omits_event();
    test_background_boxes_budget();
    test_blur_scratch_and_extreme_scale();
    test_drawing_token_limit();
    test_drawing_key_string_limit();
    test_event_glyph_limit();
    test_cache_reset_and_detect_change();
    test_font_face_limit();
    test_static_many_fonts_no_change_spam();
    test_empty_iclip_survives_prior_over_budget();
    test_tiny_limit_and_toggling();
    test_cache_limits_outline_and_metrics();
    return 0;
}
