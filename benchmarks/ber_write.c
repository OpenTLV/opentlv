// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include <opentlv/core/formats/ber.h>
#include <opentlv/io/format_io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Observe callbacks from the production writer and scanner. Stack distances
 * are sampled at the callback, relative to the same caller in every fixture. */
static const opentlv_stream_ops_t *codec;
static uintptr_t anchor;
static size_t headers, prefixes, trailers, sampled_stack;

static void sample_stack(void)
{
    volatile unsigned char marker = 0;
    uintptr_t here = (uintptr_t)&marker;
    size_t distance = (size_t)(here < anchor ? anchor - here : here - anchor);
    if (distance > sampled_stack) {
        sampled_stack = distance;
    }
}

static opentlv_result_t observe_header(const opentlv_read_limits_t *limits, const uint8_t *input,
                                       size_t size, opentlv_header_t *header,
                                       opentlv_format_diagnostic_t *diag)
{
    ++headers;
    sample_stack();
    return codec->header(limits, input, size, header, diag);
}

static void observe_prefix(const opentlv_tag_t *tag, const opentlv_measurement_t *sizes,
                           uint8_t *dest)
{
    ++prefixes;
    sample_stack();
    codec->write_prefix(tag, sizes, dest);
}

static void observe_trailer(uint8_t *dest)
{
    ++trailers;
    sample_stack();
    codec->write_trailer(dest);
}

static opentlv_format_emit_fn_t emit;

static opentlv_result_t observe_emit(const void *ctx, const opentlv_tag_t *tag,
                                     const opentlv_kind_t *kind, const opentlv_measurement_t *sizes,
                                     uint8_t *prefix, size_t prefix_size, uint8_t *trailer,
                                     size_t trailer_size, size_t *head, size_t *tail)
{
    ++prefixes;
    trailers += trailer_size != 0;
    sample_stack();
    return emit(ctx, tag, kind, sizes, prefix, prefix_size, trailer, trailer_size, head, tail);
}

#ifdef OPENTLV_BENCH_WRAP_MEMCPY
static const void *payload_source;
static size_t copies, copied, close_bytes;
static int closing;
void *__real_memcpy(void *dest, const void *src, size_t count);
void *__wrap_memcpy(void *dest, const void *src, size_t count)
{
    if (src == payload_source) {
        ++copies;
        copied += count;
    }
    if (closing) {
        close_bytes += count;
    }
    return __real_memcpy(dest, src, count);
}
#endif

static void check(opentlv_result_t code)
{
    if (code != OPENTLV_OK) {
        fprintf(stderr, "BER workload returned %d\n", (int)code);
        exit(EXIT_FAILURE);
    }
}

static void row(const char *operation, size_t depth, size_t payload, size_t extent, size_t frames)
{
    printf("%s,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu", operation, depth, payload, extent, frames, headers,
           prefixes, trailers, sampled_stack);
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    printf(",%zu,%zu,%zu", copies, copied, close_bytes);
    copies = copied = close_bytes = 0;
#else
    printf(",NA,NA,NA");
#endif
    puts("");
    headers = prefixes = trailers = sampled_stack = 0;
}

static void run(size_t depth, size_t payload_size)
{
    static const uint8_t seq = 0x30, octets = 4;
    uint8_t *payload = calloc(payload_size, 1);
    opentlv_write_frame_t *frames = calloc(depth, sizeof(*frames));
    opentlv_read_frame_t *scratch = calloc(depth, sizeof(*scratch));
    opentlv_size_t *budgets = calloc(depth, sizeof(*budgets));
    if (!payload || !frames || !scratch || !budgets) {
        abort();
    }
    opentlv_ber_limits_t limits = opentlv_ber_default_limits();
    limits.max_depth = depth;
    opentlv_format_t format;
    check(opentlv_format_init_ber(&format, &limits));
    opentlv_format_ops_t operations = *format.ops;
    emit = operations.emit;
    operations.emit = observe_emit;
    format.ops = &operations;
    codec = format.stream;
    opentlv_stream_ops_t observed = *codec;
    observed.header = observe_header;
    observed.write_prefix = observe_prefix;
    observed.write_trailer = observe_trailer;
    format.stream = &observed;
    const opentlv_form_t indefinite = OPENTLV_FORM_INDEFINITE;
    const opentlv_event_t leaf = {
        OPENTLV_EVENT_KIND_ELEMENT, 0, 0, {{&octets, 1}, {payload, payload_size}}};
    const opentlv_event_t begin = {OPENTLV_EVENT_KIND_BEGIN, 0, 0, {{&seq, 1}, {NULL, 0}}};
    const opentlv_event_t end = {OPENTLV_EVENT_KIND_END, 0, 0, {{NULL, 0}, {NULL, 0}}};
    opentlv_measurement_t m;
    check(opentlv_format_measure(&format, &leaf.element.tag, payload_size, NULL, &m));
    size_t extent = (size_t)(m.prefix + m.value);
    for (size_t i = depth; i; --i) {
        budgets[i - 1] = extent;
        check(opentlv_format_measure_form(&format, &begin.element.tag, extent, NULL,
                                          i % 2 ? &indefinite : NULL, &m));
        extent = (size_t)(m.prefix + m.value + m.trailer);
    }
    uint8_t *wire = malloc(extent), *copy = malloc(extent);
    if (!wire || !copy) {
        abort();
    }
    anchor = (uintptr_t)&format;
    opentlv_format_tree_writer_t writer;
    check(opentlv_format_tree_writer_init(&writer, wire, extent, &format, NULL, frames, depth));
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    payload_source = payload;
#endif
    for (size_t i = 0; i < depth; ++i) {
        check(opentlv_format_tree_writer_write_form(&writer, &begin, i % 2 ? NULL : &indefinite,
                                                    i % 2 ? &budgets[i] : NULL, NULL));
    }
    check(opentlv_format_tree_writer_write(&writer, &leaf, NULL, NULL));
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    closing = 1;
#endif
    for (size_t i = 0; i < depth; ++i) {
        check(opentlv_format_tree_writer_write(&writer, &end, NULL, NULL));
    }
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    closing = 0;
    if (copies != 1 || copied != payload_size || close_bytes) {
        abort();
    }
#endif
    check(opentlv_format_tree_writer_finish(&writer));
    if (writer.output.pos != extent || headers || prefixes != depth + 1 ||
        trailers != (depth + 1) / 2) {
        abort();
    }
    row("tree", depth, payload_size, extent, depth * sizeof(*frames));
    const opentlv_element_t outer = {{&seq, 1}, {wire + 2, budgets[0]}};
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    payload_source = wire + 2;
#endif
    size_t written;
    check(opentlv_format_encode_form(&format, &outer, NULL, &indefinite, scratch, depth - 1, copy,
                                     extent, &written, NULL));
    if (written != extent || memcmp(copy, wire, extent) || headers != depth) {
        abort();
    }
#ifdef OPENTLV_BENCH_WRAP_MEMCPY
    if (copies != 1 || copied != budgets[0]) {
        abort();
    }
#endif
    row("flat", depth, payload_size, extent, (depth - 1) * sizeof(*scratch));
    free(copy);
    free(wire);
    free(budgets);
    free(scratch);
    free(frames);
    free(payload);
}

int main(void)
{
    const size_t depths[] = {1, 8, 32, 128};
    const size_t sizes[] = {1, 128, 4096};
    puts("operation,depth,payload_bytes,wire_bytes,frame_bytes,child_headers,prefixes,trailers,"
         "sampled_stack_bytes,payload_copies,copied_bytes,close_copy_bytes");
    for (size_t d = 0; d < sizeof depths / sizeof depths[0]; ++d) {
        for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
            run(depths[d], sizes[s]);
        }
    }
    return 0;
}
