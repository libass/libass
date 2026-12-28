/*
 * Copyright (C) 2006 Evgeniy Stepanov <eugeni.stepanov@gmail.com>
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

#include "config.h"
#include "ass_compat.h"

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>

#include "ass_library.h"
#include "ass.h"
#include "ass_utils.h"
#include "ass_string.h"
#include "ass_priv.h"
#include "wyhash.h"

#define SCRATCH_BUFFER_ALIGNMENT 32

// Fallbacks
#ifndef HAVE_STRDUP
char *ass_strdup_fallback(const char *str)
{
    size_t len    = strlen(str) + 1;
    char *new_str = malloc(len);
    if (new_str)
        memcpy(new_str, str, len);
    return new_str;
}
#endif

#ifndef HAVE_STRNDUP
char *ass_strndup_fallback(const char *s, size_t n)
{
    char *end = memchr(s, 0, n);
    size_t len = end ? end - s : n;
    char *new = len < SIZE_MAX ? malloc(len + 1) : NULL;
    if (new) {
        memcpy(new, s, len);
        new[len] = 0;
    }
    return new;
}
#endif

void *ass_aligned_alloc(size_t alignment, size_t size, bool zero)
{
    assert(!(alignment & (alignment - 1))); // alignment must be power of 2
    if (size >= SIZE_MAX - alignment - sizeof(void *))
        return NULL;
    char *allocation = zero ? calloc(1, size + sizeof(void *) + alignment - 1)
                            : malloc(size + sizeof(void *) + alignment - 1);
    if (!allocation)
        return NULL;
    char *ptr = allocation + sizeof(void *);
    unsigned int misalign = (uintptr_t)ptr & (alignment - 1);
    if (misalign)
        ptr += alignment - misalign;
    *((void **)ptr - 1) = allocation;
    return ptr;
}

void ass_aligned_free(void *ptr)
{
    if (ptr)
        free(*((void **)ptr - 1));
}

void *ass_scratch_alloc(ASS_ScratchBuffer *scratch, size_t size)
{
    if (scratch->capacity < size) {
        size_t capacity = FFMAX(size, 4096);
        // Round up to a power of two when representable.
        if (capacity <= SIZE_MAX / 2 + 1)
            capacity = (size_t) 2 << ass_ilog2(capacity - 1);
        void *buffer = ass_aligned_alloc(SCRATCH_BUFFER_ALIGNMENT, capacity, false);
        if (!buffer)
            return NULL;
        ass_aligned_free(scratch->buffer);
        scratch->buffer = buffer;
        scratch->capacity = capacity;
    }
    return scratch->buffer;
}

/**
 * This works similar to realloc(ptr, nmemb * size), but checks for overflow.
 *
 * Unlike some implementations of realloc, this never acts as a call to free().
 * If the total size is 0, it is bumped up to 1. This means a NULL return always
 * means allocation failure, and the unportable realloc(0, 0) case is avoided.
 */
void *ass_realloc_array(void *ptr, size_t nmemb, size_t size)
{
    if (nmemb > (SIZE_MAX / size))
        return NULL;
    size *= nmemb;
    if (size < 1)
        size = 1;

    return realloc(ptr, size);
}

/**
 * Like ass_realloc_array(), but:
 * 1. on failure, return the original ptr value, instead of NULL
 * 2. set errno to indicate failure (errno!=0) or success (errno==0)
 */
void *ass_try_realloc_array(void *ptr, size_t nmemb, size_t size)
{
    void *new_ptr = ass_realloc_array(ptr, nmemb, size);
    if (new_ptr) {
        errno = 0;
        return new_ptr;
    } else {
        errno = ENOMEM;
        return ptr;
    }
}

void ass_msg(ASS_Library *priv, int lvl, const char *fmt, ...)
{
    va_list va;
    va_start(va, fmt);
    priv->msg_callback(lvl, fmt, va, priv->msg_callback_data);
    va_end(va);
}

unsigned ass_utf8_get_char(char **str)
{
    uint8_t *strp = (uint8_t *) * str;
    unsigned c = *strp++;
    unsigned mask = 0x80;
    int len = -1;
    while (c & mask) {
        mask >>= 1;
        len++;
    }
    if (len <= 0 || len > 4)
        goto no_utf8;
    c &= mask - 1;
    while ((*strp & 0xc0) == 0x80) {
        if (len-- <= 0)
            goto no_utf8;
        c = (c << 6) | (*strp++ & 0x3f);
    }
    if (len)
        goto no_utf8;
    *str = (char *) strp;
    return c;

  no_utf8:
    strp = (uint8_t *) * str;
    c = *strp++;
    *str = (char *) strp;
    return c;
}

/**
 * Original version from http://www.cprogramming.com/tutorial/utf8.c
 * \brief Converts a single UTF-32 code point to UTF-8
 * \param dest Buffer to write to. Writes a NULL terminator.
 * \param ch 32-bit character code to convert
 * \return number of bytes written
 * converts a single character and ASSUMES YOU HAVE ENOUGH SPACE
 */
unsigned ass_utf8_put_char(char *dest, uint32_t ch)
{
    char *orig_dest = dest;

    if (ch < 0x80) {
        *dest++ = (char)ch;
    } else if (ch < 0x800) {
        *dest++ = (ch >> 6) | 0xC0;
        *dest++ = (ch & 0x3F) | 0x80;
    } else if (ch < 0x10000) {
        *dest++ = (ch >> 12) | 0xE0;
        *dest++ = ((ch >> 6) & 0x3F) | 0x80;
        *dest++ = (ch & 0x3F) | 0x80;
    } else if (ch < 0x110000) {
        *dest++ = (ch >> 18) | 0xF0;
        *dest++ = ((ch >> 12) & 0x3F) | 0x80;
        *dest++ = ((ch >> 6) & 0x3F) | 0x80;
        *dest++ = (ch & 0x3F) | 0x80;
    }

    *dest = '\0';
    return dest - orig_dest;
}

/**
 * \brief Parse UTF-16 and return the code point of the sequence starting at src.
 * \param src pointer to a pointer to the start of the UTF-16 data
 *            (will be set to the start of the next code point)
 * \return the code point
 */
static uint32_t ass_read_utf16be(uint8_t **src, size_t bytes)
{
    if (bytes < 2)
        goto too_short;

    uint32_t cp = ((*src)[0] << 8) | (*src)[1];
    *src += 2;
    bytes -= 2;

    if (cp >= 0xD800 && cp <= 0xDBFF) {
        if (bytes < 2)
            goto too_short;

        uint32_t cp2 = ((*src)[0] << 8) | (*src)[1];

        if (cp2 < 0xDC00 || cp2 > 0xDFFF)
            return 0xFFFD;

        *src += 2;

        cp = 0x10000 + ((cp - 0xD800) << 10) + (cp2 - 0xDC00);
    }

    if (cp >= 0xDC00 && cp <= 0xDFFF)
        return 0xFFFD;

    return cp;

too_short:
    *src += bytes;
    return 0xFFFD;
}

void ass_utf16be_to_utf8(char *dst, size_t dst_size, uint8_t *src, size_t src_size)
{
    uint8_t *end = src + src_size;

    if (!dst_size)
        return;

    while (src < end) {
        uint32_t cp = ass_read_utf16be(&src, end - src);
        if (dst_size < 5)
            break;
        unsigned s = ass_utf8_put_char(dst, cp);
        dst += s;
        dst_size -= s;
    }

    *dst = '\0';
}

/*
 * Style name lookup.
 *
 * Both the event Style field and the \r override resolve a style name for
 * every event. A plain reverse scan over track->styles makes parsing (and
 * \r handling at render time) quadratic in the number of styles whenever
 * events reference a style defined early in the script -- the common case,
 * since "Default" is normally defined first: a script with N styles and N
 * such events costs O(N^2) string comparisons, so a few megabytes of
 * attacker-controlled subtitle data can stall a player for seconds.
 *
 * Keep an incrementally maintained open-addressing hash index from style
 * name to style id in parser_priv instead. Styles are inserted in
 * definition order and a later duplicate overwrites the earlier entry, so
 * the result is identical to the historical reverse scan (last definition
 * wins). Insertion is amortized O(1) per style, including when styles and
 * events are interleaved in streamed chunks, and lookups are O(1)
 * expected, including for names that do not exist. Small tracks keep using
 * the linear scan and never allocate the index. If allocation fails, fall
 * back to the linear scan.
 *
 * The index assumes style names do not change after a style has been
 * indexed. That holds for all parsing paths (names are set before the
 * style becomes visible to lookups, and a failed style line only removes
 * the last style, which is handled by resetting the index below); direct
 * struct modification already forbids mixing manual edits with further
 * track-modifying API calls (see ass_types.h).
 */
#define ASS_STYLE_INDEX_MIN 32

static bool style_name_equal(const char *style_name,
                             const char *name, size_t len)
{
    return style_name && strncmp(style_name, name, len) == 0 &&
           style_name[len] == '\0';
}

static int lookup_style_linear(ASS_Track *track, const char *name, size_t len)
{
    for (int i = track->n_styles - 1; i >= 0; --i) {
        if (style_name_equal(track->styles[i].Name, name, len))
            return i;
    }
    return -1;
}

// Insert styles[sid] into the index, which must have a free slot.
// A duplicate name overwrites the previous (earlier) definition.
static void style_index_insert(ASS_Track *track, int sid)
{
    ASS_ParserPriv *priv = track->parser_priv;
    const char *name = track->styles[sid].Name;
    if (!name)
        return;
    size_t mask = priv->style_index_size - 1;
    size_t pos = wyhash(name, strlen(name), 0, _wyp) & mask;
    while (priv->style_index[pos]) {
        int other = priv->style_index[pos] - 1;
        if (strcmp(track->styles[other].Name, name) == 0)
            break;
        pos = (pos + 1) & mask;
    }
    priv->style_index[pos] = sid + 1;
}

// Grow (or first allocate) the index so that n_styles entries fit at a
// load factor of at most 0.7, rehashing the entries already present.
// Returns false on allocation failure, leaving no index behind.
static bool style_index_reserve(ASS_Track *track)
{
    ASS_ParserPriv *priv = track->parser_priv;
    size_t size = priv->style_index_size ? priv->style_index_size : 128;
    while ((size_t) track->n_styles * 10 > size * 7) {
        if (size > SIZE_MAX / 2)
            return false;
        size *= 2;
    }
    if (size == priv->style_index_size)
        return true;
    int *index = calloc(size, sizeof(*index));
    if (!index) {
        free(priv->style_index);
        priv->style_index = NULL;
        priv->style_index_size = 0;
        priv->style_index_n = 0;
        return false;
    }
    int *old = priv->style_index;
    size_t old_size = priv->style_index_size;
    priv->style_index = index;
    priv->style_index_size = size;
    for (size_t i = 0; i < old_size; ++i) {
        if (old[i])
            style_index_insert(track, old[i] - 1);
    }
    free(old);
    return true;
}

/**
 * \brief find style by name, exactly matching the last definition
 * \param track track
 * \param name style name (not necessarily NUL-terminated)
 * \param len style name length
 * \return index in track->styles, or -1 if no style has the given name
 */
int ass_lookup_style_index(ASS_Track *track, const char *name, size_t len)
{
    if (!track->parser_priv || track->n_styles < ASS_STYLE_INDEX_MIN)
        return lookup_style_linear(track, name, len);

    ASS_ParserPriv *priv = track->parser_priv;
    if (priv->style_index_n > track->n_styles) {
        // Styles were removed (failed style line); start over.
        if (priv->style_index)
            memset(priv->style_index, 0,
                   priv->style_index_size * sizeof(*priv->style_index));
        priv->style_index_n = 0;
    }
    if (!style_index_reserve(track))
        return lookup_style_linear(track, name, len);
    while (priv->style_index_n < track->n_styles) {
        style_index_insert(track, priv->style_index_n);
        ++priv->style_index_n;
    }

    size_t mask = priv->style_index_size - 1;
    size_t pos = wyhash(name, len, 0, _wyp) & mask;
    while (priv->style_index[pos]) {
        int sid = priv->style_index[pos] - 1;
        if (style_name_equal(track->styles[sid].Name, name, len))
            return sid;
        pos = (pos + 1) & mask;
    }
    return -1;
}

/**
 * \brief find style by name the common way (\r matches differently)
 * \param track track
 * \param name style name
 * \return index in track->styles
 * Returns 0 if no styles found => expects at least 1 style.
 * Parsing code always adds "Default" style in the beginning.
 */
int ass_lookup_style(ASS_Track *track, char *name)
{
    int i;
    // '*' seem to mean literally nothing;
    // VSFilter removes them as soon as it can
    while (*name == '*')
        ++name;
    // VSFilter then normalizes the case of "Default"
    // (only in contexts where this function is called)
    if (ass_strcasecmp(name, "Default") == 0)
        name = "Default";
    i = ass_lookup_style_index(track, name, strlen(name));
    if (i >= 0)
        return i;
    i = track->default_style;
    ass_msg(track->library, MSGL_WARN,
            "[%p]: Warning: no style named '%s' found, using '%s'",
            track, name, track->styles[i].Name);
    return i;
}
