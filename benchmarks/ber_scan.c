// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* Input and workspace construction are outside the timed section. Every call
 * traverses exactly one root and checks the published extent. */
#ifdef OPENTLV_BENCH_TRACE_LOADS
#include "ber_scan_trace.h"
#endif

enum layout { definite, indefinite, alternating };
enum traversal { flat, tree, skip };

static int is_indefinite(enum layout layout, size_t level)
{
    return layout == indefinite || (layout == alternating && level % 2);
}

static size_t make_input(uint8_t *wire, size_t children, size_t depth, enum layout layout)
{
    size_t *sizes = calloc(depth, sizeof(*sizes));
    if (!sizes) {
        abort();
    }
    size_t extent = children * 2;
    for (size_t i = depth; i; --i) {
        sizes[i - 1] = extent;
        size_t width;
        if (opentlv_ber_length_measure(extent, &width) != OPENTLV_OK) {
            abort();
        }
        extent += is_indefinite(layout, i - 1) ? 4 : 1 + width;
    }
    size_t pos = 0;
    for (size_t i = 0; i < depth; ++i) {
        wire[pos++] = 0x30;
        if (is_indefinite(layout, i)) {
            wire[pos++] = 0x80;
        } else {
            size_t width;
            if (opentlv_ber_length_encode(sizes[i], wire + pos, extent - pos, &width, NULL) !=
                OPENTLV_OK) {
                abort();
            }
            pos += width;
        }
    }
    for (size_t n = 0; n < children; ++n) {
        wire[pos++] = 5;
        wire[pos++] = 0;
    }
    while (pos < extent) {
        wire[pos++] = 0;
    }
    free(sizes);
    return extent;
}

static size_t traverse(const opentlv_format_t *format, const uint8_t *wire, size_t size,
                       size_t depth, size_t fragment, enum traversal op,
                       opentlv_read_frame_t *frames, opentlv_read_frame_t *scratch, size_t children)
{
    opentlv_format_reader_t reader;
    opentlv_format_tree_reader_t structural;
    size_t visible = fragment < size ? fragment : size;
    const opentlv_result_t init =
        op == flat
            ? opentlv_format_reader_init_workspace(&reader, wire, visible, format, scratch, depth)
            : opentlv_format_tree_reader_init_workspace(&structural, wire, visible, format, NULL,
                                                        frames, depth, op == skip ? scratch : NULL,
                                                        op == skip ? depth : 0);
    if (init != OPENTLV_OK) {
        abort();
    }
    size_t events = 0, calls = 0;
    int skipping = 0;
    for (;;) {
        ++calls;
        opentlv_result_t code;
        opentlv_decoded_t item;
        opentlv_event_t event;
        if (op == flat) {
            code = opentlv_format_reader_next(&reader, &item, NULL);
            if (code == OPENTLV_OK && item.framing.extent == size) {
                return calls;
            }
        } else if (skipping) {
            code = opentlv_format_tree_reader_skip_diagnostic(&structural, NULL);
            if (code == OPENTLV_OK) {
                skipping = 0;
                continue;
            }
        } else {
            code = opentlv_format_tree_reader_next(&structural, &event, NULL);
            if (code == OPENTLV_OK) {
                ++events;
                if (event.kind == OPENTLV_EVENT_KIND_END && !event.depth) {
                    if (structural.input.pos != size ||
                        events != (op == skip ? 2 : depth * 2 + children)) {
                        abort();
                    }
                    return calls;
                }
                skipping = op == skip && events == 1;
                continue;
            }
        }
        if (code != OPENTLV_ERR_TRUNCATED || visible == size) {
            abort();
        }
        visible += fragment < size - visible ? fragment : size - visible;
        code = op == flat ? opentlv_format_reader_extend(&reader, visible)
                          : opentlv_format_tree_reader_extend(&structural, visible);
        if (code != OPENTLV_OK) {
            abort();
        }
    }
}

static void run(size_t children, size_t depth, enum layout layout)
{
    const char *layouts[] = {"definite", "indefinite", "alternating"};
    const char *operations[] = {"flat", "tree", "skip"};
    const size_t fragments[] = {SIZE_MAX, 64, 1};
    uint8_t *wire = malloc(2 * children + 10 * depth);
    opentlv_read_frame_t *frames = calloc(depth, sizeof(*frames));
    opentlv_read_frame_t *scratch = calloc(depth, sizeof(*scratch));
    if (!wire || !frames || !scratch) {
        abort();
    }
    const size_t size = make_input(wire, children, depth, layout);
    opentlv_format_t format;
    opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    limits.max_depth = depth;
    if (opentlv_format_init_ber(&format, &limits) != OPENTLV_OK) {
        abort();
    }
#ifndef OPENTLV_BENCH_TRACE_LOADS
    const size_t repeats = 100000 / size + 1;
#endif
    for (int op = flat; op <= skip; ++op) {
        for (size_t f = 0; f < 3; ++f) {
            size_t calls = 0;
            const size_t fragment = fragments[f] < size ? fragments[f] : size;
#ifdef OPENTLV_BENCH_TRACE_LOADS
            stack_anchor = (uintptr_t)&calls;
            ber_trace_start(wire, size);
            calls = traverse(&format, wire, size, depth, fragment, (enum traversal)op, frames,
                             scratch, children);
            printf("%s,%s,%zu,%zu,%zu,%zu,%zu,", layouts[layout], operations[op], size, depth,
                   fragment, calls, depth * sizeof(*scratch) * (op == skip ? 2 : 1));
            ber_trace_finish();
#else
            const clock_t start = clock();
            for (size_t r = 0; r < repeats; ++r) {
                calls = traverse(&format, wire, size, depth, fragment, (enum traversal)op, frames,
                                 scratch, children);
            }
            const double ns = (double)(clock() - start) * 1e9 / CLOCKS_PER_SEC;
            const size_t cursor =
                op == flat ? sizeof(opentlv_format_reader_t) : sizeof(opentlv_format_tree_reader_t);
            const size_t workspace = depth * sizeof(*scratch) * (op == skip ? 2 : 1);
            printf("%s,%s,%zu,%zu,%zu,%zu,%zu,%zu,%.2f\n", layouts[layout], operations[op], size,
                   depth, fragment, calls, cursor, workspace, ns / repeats / size);
#endif
        }
    }
    free(scratch);
    free(frames);
    free(wire);
}

int main(void)
{
    const size_t widths[] = {1, 256, 4096};
#ifdef OPENTLV_BENCH_TRACE_LOADS
    const size_t depths[] = {1, 8, 128, 4096};
    puts("form,operation,bytes,depth,fragment,calls,workspace_bytes,distinct_bytes,reread_bytes,"
         "stack_sample_bytes");
#else
    const size_t depths[] = {1, 8, 32, 128};
    puts("form,operation,bytes,depth,fragment,calls,cursor_bytes,workspace_bytes,ns_per_byte");
#endif
    for (size_t w = 0; w < 3; ++w) {
        for (size_t d = 0; d < 4; ++d) {
            for (int layout = definite; layout <= alternating; ++layout) {
                run(widths[w], depths[d], (enum layout)layout);
            }
        }
    }
    return 0;
}
