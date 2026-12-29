// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_BENCHMARKS_BER_SCAN_TRACE_H
#define OPENTLV_BENCHMARKS_BER_SCAN_TRACE_H

/* Linux/Clang measurement build. Instrument the Core translation units only.
 * Count each byte of a scalar wire load, including repeated loads in one call.
 * The driver and the callbacks themselves must remain uninstrumented. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uintptr_t wire_start, stack_anchor;
static size_t wire_size, reads, distinct, stack_distance;
static unsigned char *seen;

static void ber_trace_start(const uint8_t *wire, size_t size)
{
    seen = calloc(size, 1);
    if (!seen) {
        abort();
    }
    wire_start = (uintptr_t)wire;
    wire_size = size;
    reads = distinct = stack_distance = 0;
}

static void record_load(const void *address, size_t width)
{
    const uintptr_t offset = (uintptr_t)address - wire_start;
    if (offset >= wire_size) {
        return;
    }
    if (width > wire_size - offset) {
        abort();
    }
    for (size_t i = 0; i < width; ++i) {
        if (!seen[offset + i]) {
            seen[offset + i] = 1;
            ++distinct;
        }
    }
    reads += width;
    const uintptr_t here = (uintptr_t)&width;
    const size_t distance = stack_anchor > here ? stack_anchor - here : here - stack_anchor;
    if (distance > stack_distance) {
        stack_distance = distance;
    }
}

#define TRACE_LOAD(width)                                                                          \
    void __sanitizer_cov_load##width(const void *address)                                          \
    {                                                                                              \
        record_load(address, width);                                                               \
    }

TRACE_LOAD(1)
TRACE_LOAD(2)
TRACE_LOAD(4)
TRACE_LOAD(8)
TRACE_LOAD(16)

static void ber_trace_finish(void)
{
    if (!distinct) {
        abort();
    }
    printf("%zu,%zu,%zu\n", distinct, reads - distinct, stack_distance);
    wire_size = 0;
    free(seen);
}

#endif
