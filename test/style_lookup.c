/*
 * Regression test for style name resolution with many styles.
 *
 * Events referencing a style defined early in the script (the common
 * case: "Default" is normally first) used to cost a full reverse scan
 * over all styles per event, making parsing quadratic. This test pins
 * the observable semantics that the indexed lookup must preserve:
 * first/last style, last duplicate definition wins, unknown names fall
 * back to the default style, and styles added after events (streamed
 * chunks) are found by later events. It deliberately does not assert
 * on timing.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ass.h"
#include "ass_types.h"

#define N_STYLES 5000

static int failures;

static void check(const char *what, int got, int expected)
{
    if (got != expected) {
        fprintf(stderr, "FAIL %s: got %d, expected %d\n", what, got, expected);
        ++failures;
    }
}

int main(void)
{
    ASS_Library *library = ass_library_init();
    ASS_Track *track = ass_new_track(library);
    if (!library || !track)
        return 1;

    // Header plus N_STYLES styles; S000000 is redefined at the end.
    size_t cap = 128 + (size_t) (N_STYLES + 1) * 40;
    char *script = malloc(cap);
    if (!script)
        return 1;
    size_t len = snprintf(script, cap,
                          "[Script Info]\nScriptType: v4.00+\n\n"
                          "[V4+ Styles]\nFormat: Name, Fontname, Fontsize\n");
    for (int i = 0; i < N_STYLES; ++i)
        len += snprintf(script + len, cap - len, "Style: S%06d,Arial,20\n", i);
    len += snprintf(script + len, cap - len, "Style: S000000,Arial,30\n");
    len += snprintf(script + len, cap - len,
                    "\n[Events]\nFormat: Start, End, Style, Text\n"
                    "Dialogue: 0:00:00.00,0:00:01.00,S000000,first\n"
                    "Dialogue: 0:00:00.00,0:00:01.00,S004999,last\n"
                    "Dialogue: 0:00:00.00,0:00:01.00,NoSuchStyle,missing\n");
    ass_process_data(track, script, (int) len);
    free(script);

    check("n_styles", track->n_styles, N_STYLES + 2); // + implicit Default
    check("n_events", track->n_events, 3);
    // The implicit Default style is first, then S000000..S004999, then the
    // S000000 redefinition; the redefinition must win for S000000.
    check("duplicate last wins", track->events[0].Style, N_STYLES + 1);
    check("last style", track->events[1].Style, N_STYLES);
    check("missing falls back to default", track->events[2].Style,
          track->default_style);

    // A style defined after events have been processed (streamed input)
    // must be resolvable by subsequent events.
    char chunk[] = "[V4+ Styles]\nFormat: Name, Fontname, Fontsize\n"
                   "Style: LateStyle,Arial,20\n"
                   "[Events]\nFormat: Start, End, Style, Text\n"
                   "Dialogue: 0:00:02.00,0:00:03.00,LateStyle,late\n"
                   "Dialogue: 0:00:02.00,0:00:03.00,S000001,early\n";
    ass_process_data(track, chunk, (int) strlen(chunk));
    check("n_events after chunk", track->n_events, 5);
    check("late style", track->events[3].Style, N_STYLES + 2);
    check("early style after growth", track->events[4].Style, 2);

    ass_free_track(track);
    ass_library_done(library);
    if (failures)
        return 1;
    printf("style_lookup: OK\n");
    return 0;
}
