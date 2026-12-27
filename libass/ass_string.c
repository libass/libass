/*
 * Copyright (C) 2015 Grigori Goronzy <greg@kinoho.net>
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

#include "ass_string.h"

#include <utf8proc.h>

static int32_t next_case_key(const char **str)
{
    const uint8_t *s = (const uint8_t *) *str;
    if (*s < 0x80) {
        // ASCII fast path: parsing calls this for every field of every event.
        (*str)++;
        return *s >= 'a' && *s <= 'z' ? *s - ('a' - 'A') : *s;
    }

    utf8proc_int32_t ch;
    utf8proc_ssize_t len = utf8proc_iterate(s, -1, &ch);
    if (len < 0) {
        (*str)++;
        // Keep each invalid byte distinct from every Unicode scalar value.
        return 0x110000 + *s;
    }

    *str += len;
    // Like Windows, fold to uppercase but never to ASCII (ı -> I, ſ -> S),
    // so that ASCII keywords still only match ASCII.
    utf8proc_int32_t upper = utf8proc_toupper(ch);
    return upper < 0x80 ? ch : upper;
}

int ass_strcasecmp(const char *s1, const char *s2)
{
    int32_t a, b;

    do {
        a = next_case_key(&s1);
        b = next_case_key(&s2);
    } while (a && a == b);

    return a - b;
}

int ass_strncasecmp(const char *s1, const char *s2, size_t n)
{
    int32_t a, b;
    const char *last = s1 + n;

    do {
        a = next_case_key(&s1);
        b = next_case_key(&s2);
    } while (s1 < last && a && a == b);

    return a - b;
}

