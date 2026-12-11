// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/reader/tree_reader.h"
#include "opentlv/io/reader/reader.h"
#include "../internal/diagnostic.h"

/* Every cursor operation needs the input and, below its capacity, the workspace. */
OPENTLV_NODISCARD static int missing_storage(const opentlv_tree_reader_t *reader)
{
    return (!reader->data && reader->size != 0) || (!reader->frames && reader->capacity != 0);
}

/* Bound the next read by the innermost open value, or by the input at depth zero. */
OPENTLV_NODISCARD static opentlv_result_t current_limit(const opentlv_tree_reader_t *reader,
                                                        size_t *limit)
{
    if (reader->depth > reader->capacity) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    size_t end = reader->size;
    if (reader->depth != 0) {
        end = reader->frames[reader->depth - 1].end;
    }
    if (end > reader->size || reader->pos > end) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *limit = end;
    return OPENTLV_OK;
}

/* Repeat the BEGIN of the innermost open element from its frame and close it. */
OPENTLV_NODISCARD static opentlv_result_t close_element(opentlv_tree_reader_t *reader,
                                                        opentlv_event_t *event,
                                                        opentlv_diagnostic_t *diagnostic)
{
    size_t header_size;
    const opentlv_result_t result = opentlv_fixed_format_header_size(&reader->format, &header_size);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    const size_t depth = reader->depth - 1;
    const opentlv_frame_t frame = reader->frames[depth];
    /* The frame's end lies within the input, but its start is caller-visible state. */
    if (frame.end < header_size || frame.start > frame.end - header_size) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_INVALID_ARG);
    }
    const uint8_t *start = reader->data + frame.start;
    const opentlv_event_t closed = {OPENTLV_EVENT_KIND_END,
                                    depth,
                                    frame.start,
                                    {{start, reader->format.identifier.size},
                                     {start + header_size, frame.end - frame.start - header_size}}};
    *event = closed;
    reader->depth = depth;
    return opentlv_diagnostic_report(diagnostic, OPENTLV_OK);
}

opentlv_result_t opentlv_tree_reader_init(opentlv_tree_reader_t *reader, const uint8_t *data,
                                          size_t size, const opentlv_fixed_format_t *format,
                                          const opentlv_classifier_t *classifier,
                                          opentlv_frame_t *frames, size_t capacity)
{
    if (!reader || (!data && size != 0) || !classifier || !classifier->classify ||
        (!frames && capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t header_size;
    const opentlv_result_t result = opentlv_fixed_format_header_size(format, &header_size);
    if (result == OPENTLV_OK) {
        const opentlv_tree_reader_t initial = {data,        size,   0,        *format,
                                               *classifier, frames, capacity, 0};
        *reader = initial;
    }
    return result;
}

opentlv_result_t opentlv_tree_reader_next(opentlv_tree_reader_t *reader, opentlv_event_t *event)
{
    return opentlv_tree_reader_next_with_diagnostic(reader, event, NULL);
}

opentlv_result_t opentlv_tree_reader_next_with_diagnostic(opentlv_tree_reader_t *reader,
                                                          opentlv_event_t *event,
                                                          opentlv_diagnostic_t *diagnostic)
{
    if (!reader || !event || missing_storage(reader)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    size_t limit;
    opentlv_result_t result = current_limit(reader, &limit);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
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
    opentlv_element_t element;
    size_t consumed;
    result = opentlv_element_read_with_diagnostic(start, limit - pos, &reader->format, &element,
                                                  &consumed, diagnostic);
    if (result == OPENTLV_ERR_TRUNCATED) {
        /* More input can complete a root, but never a child of a complete parent. */
        if (reader->depth != 0) {
            result = OPENTLV_ERR_NESTING;
        }
        if (diagnostic) {
            diagnostic->result = result;
            diagnostic->offset += pos;
        }
        return result;
    }
    if (result != OPENTLV_OK) {
        return result;
    }

    opentlv_kind_t kind = OPENTLV_KIND_PRIMITIVE;
    result = opentlv_classifier_classify(&reader->classifier, &element.tag, &kind);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    const size_t depth = reader->depth;
    if (kind == OPENTLV_KIND_PRIMITIVE) {
        const opentlv_event_t published = {OPENTLV_EVENT_KIND_ELEMENT, depth, pos, element};
        *event = published;
        reader->pos = pos + consumed;
        return OPENTLV_OK;
    }
    if (depth == reader->capacity) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_DEPTH);
    }
    const opentlv_event_t published = {OPENTLV_EVENT_KIND_BEGIN, depth, pos, element};
    const opentlv_frame_t frame = {pos, pos + consumed};
    *event = published;
    reader->frames[depth] = frame;
    reader->depth = depth + 1;
    /* The first child starts just past the header. The value fits in consumed. */
    reader->pos = pos + (consumed - (size_t)element.value.size);
    return OPENTLV_OK;
}

opentlv_result_t opentlv_tree_reader_skip(opentlv_tree_reader_t *reader)
{
    if (!reader || missing_storage(reader)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t limit;
    const opentlv_result_t result = current_limit(reader, &limit);
    if (result != OPENTLV_OK) {
        return result;
    }
    if (reader->depth == 0) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    reader->pos = limit;
    return OPENTLV_OK;
}
