// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/reader/tree_reader.h"
#include "opentlv/io/reader/reader.h"
#include "../internal/diagnostic.h"

/* Every cursor operation needs the input and, below its capacity, the workspace. */
static int missing_storage(const tlv_tree_reader_t *reader)
{
    return (!reader->data && reader->size != 0) || (!reader->frames && reader->capacity != 0);
}

/* Bound the next read by the innermost open value, or by the input at depth zero. */
static tlv_result_t current_limit(const tlv_tree_reader_t *reader, size_t *limit)
{
    if (reader->depth > reader->capacity) {
        return TLV_ERR_INVALID_ARG;
    }
    size_t end = reader->size;
    if (reader->depth != 0) {
        end = reader->frames[reader->depth - 1].end;
    }
    if (end > reader->size || reader->pos > end) {
        return TLV_ERR_INVALID_ARG;
    }
    *limit = end;
    return TLV_OK;
}

/* Repeat the BEGIN of the innermost open element from its frame and close it. */
static tlv_result_t close_element(tlv_tree_reader_t *reader, tlv_event_t *event,
                                  tlv_diagnostic_t *diagnostic)
{
    size_t header_size;
    const tlv_result_t result = tlv_fixed_header_size(&reader->format, &header_size);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    const size_t depth = reader->depth - 1;
    const tlv_frame_t frame = reader->frames[depth];
    /* The frame's end lies within the input, but its start is caller-visible state. */
    if (frame.end < header_size || frame.start > frame.end - header_size) {
        return report_result(diagnostic, TLV_ERR_INVALID_ARG);
    }
    const uint8_t *start = reader->data + frame.start;
    const tlv_event_t closed = {TLV_EVENT_END,
                                depth,
                                frame.start,
                                {{start, reader->format.identifier.size},
                                 {start + header_size, frame.end - frame.start - header_size}}};
    *event = closed;
    reader->depth = depth;
    return report_result(diagnostic, TLV_OK);
}

tlv_result_t tlv_tree_reader_init(tlv_tree_reader_t *reader, const uint8_t *data, size_t size,
                                  const tlv_fixed_format_t *format,
                                  const tlv_classifier_t *classifier, tlv_frame_t *frames,
                                  size_t capacity)
{
    if (!reader || (!data && size != 0) || !classifier || !classifier->classify ||
        (!frames && capacity != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    size_t header_size;
    const tlv_result_t result = tlv_fixed_header_size(format, &header_size);
    if (result == TLV_OK) {
        const tlv_tree_reader_t initial = {data,        size,   0,        *format,
                                           *classifier, frames, capacity, 0};
        *reader = initial;
    }
    return result;
}

tlv_result_t tlv_tree_reader_next(tlv_tree_reader_t *reader, tlv_event_t *event)
{
    return tlv_tree_reader_next_with_diagnostic(reader, event, NULL);
}

tlv_result_t tlv_tree_reader_next_with_diagnostic(tlv_tree_reader_t *reader, tlv_event_t *event,
                                                  tlv_diagnostic_t *diagnostic)
{
    if (!reader || !event || missing_storage(reader)) {
        return report_result(diagnostic, TLV_ERR_NULL_ARG);
    }
    size_t limit;
    tlv_result_t result = current_limit(reader, &limit);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    const size_t pos = reader->pos;
    if (reader->depth != 0 && pos == limit) {
        return close_element(reader, event, diagnostic);
    }

    /* The flat reader frames the element within the remaining extent. */
    const uint8_t *start = reader->data;
    if (pos != 0) {
        start += pos;
    }
    tlv_element_t element;
    size_t consumed;
    result = tlv_read_with_diagnostic(start, limit - pos, &reader->format, &element, &consumed,
                                      diagnostic);
    if (result == TLV_ERR_TRUNCATED) {
        /* More input can complete a root, but never a child of a complete parent. */
        if (reader->depth != 0) {
            result = TLV_ERR_NESTING;
        }
        if (diagnostic) {
            diagnostic->result = result;
            diagnostic->offset += pos;
        }
        return result;
    }
    if (result != TLV_OK) {
        return result;
    }

    tlv_kind_t kind = TLV_KIND_PRIMITIVE;
    result = tlv_classify(&reader->classifier, &element.tag, &kind);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    const size_t depth = reader->depth;
    if (kind == TLV_KIND_PRIMITIVE) {
        const tlv_event_t published = {TLV_EVENT_ELEMENT, depth, pos, element};
        *event = published;
        reader->pos = pos + consumed;
        return TLV_OK;
    }
    if (depth == reader->capacity) {
        return report_result(diagnostic, TLV_ERR_DEPTH);
    }
    const tlv_event_t published = {TLV_EVENT_BEGIN, depth, pos, element};
    const tlv_frame_t frame = {pos, pos + consumed};
    *event = published;
    reader->frames[depth] = frame;
    reader->depth = depth + 1;
    /* The first child starts just past the header. The value fits in consumed. */
    reader->pos = pos + (consumed - (size_t)element.value.size);
    return TLV_OK;
}

tlv_result_t tlv_tree_reader_skip(tlv_tree_reader_t *reader)
{
    if (!reader || missing_storage(reader)) {
        return TLV_ERR_NULL_ARG;
    }
    size_t limit;
    const tlv_result_t result = current_limit(reader, &limit);
    if (result != TLV_OK) {
        return result;
    }
    if (reader->depth == 0) {
        return TLV_ERR_INVALID_ARG;
    }
    reader->pos = limit;
    return TLV_OK;
}
