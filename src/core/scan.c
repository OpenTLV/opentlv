// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/format.h"

static size_t earlier(size_t left, size_t right)
{
    return left < right ? left : right;
}

static opentlv_result_t status(opentlv_format_diagnostic_t *diag, opentlv_result_t code)
{
    if (diag) {
        *diag = (opentlv_format_diagnostic_t){0};
        diag->result = code;
    }
    return code;
}

/* A field can be known to cross a boundary before all bytes preceding that
 * boundary are readable. The diagnostic still counts only readable bytes. */
static opentlv_result_t field_result(opentlv_format_diagnostic_t *diag,
                                     opentlv_format_diagnostic_t field, size_t start, size_t hard,
                                     size_t budget)
{
    field.offset += start;
    if (field.result == OPENTLV_ERR_TRUNCATED) {
        const opentlv_size_t needed = field.has_required ? field.required : field.available + 1;
        const size_t limit = earlier(hard, budget);
        if (limit != SIZE_MAX && needed > limit - field.offset) {
            field.result = budget < hard ? OPENTLV_ERR_LIMIT : OPENTLV_ERR_NESTING;
        }
    }
    if (diag) {
        *diag = field;
    }
    return field.result;
}

static opentlv_result_t value_error(opentlv_format_diagnostic_t *diag, opentlv_result_t code,
                                    size_t offset, uint64_t count, size_t available)
{
    if (diag) {
        const int known = code == OPENTLV_ERR_TRUNCATED || code == OPENTLV_ERR_NESTING;
        *diag = (opentlv_format_diagnostic_t){
            code,     OPENTLV_DIAGNOSTIC_FIELD_VALUE, 1, known, 1, offset, known ? count : 0,
            available};
    }
    return code;
}

static void close_frame(const uint8_t *input, opentlv_scan_t *scan,
                        const opentlv_read_frame_t *frame, size_t trailer, opentlv_event_t *event,
                        opentlv_decoded_t *item)
{
    const size_t start = frame->start;
    const size_t prefix = frame->value_begin - start;
    const size_t tag = frame->element.tag.size;
    const size_t end = scan->pos - start;
    const opentlv_element_t element = {frame->element.tag,
                                       {input + frame->value_begin, end - prefix}};
    *item = (opentlv_decoded_t){
        {end + trailer, prefix, end, 0, tag, tag, prefix - tag, 1, OPENTLV_KIND_CONSTRUCTED},
        element,
        {input + start + tag, prefix - tag},
        frame->indefinite ? OPENTLV_FORM_INDEFINITE : OPENTLV_FORM_DEFINITE};
    --scan->depth;
    *event = (opentlv_event_t){OPENTLV_EVENT_KIND_END, scan->depth, start, element};
    scan->pos += trailer;
}

opentlv_result_t opentlv_format_scan_event(const opentlv_format_t *format, const uint8_t *input,
                                           size_t size, opentlv_scan_t *scan,
                                           const opentlv_classifier_t *classifier,
                                           int opaque_definite, opentlv_event_t *event,
                                           opentlv_decoded_t *item,
                                           opentlv_format_diagnostic_t *diag)
{
    if (!format || !scan || !item || !event || (!input && size) ||
        (!scan->frames && scan->capacity)) {
        return status(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (!format->stream || scan->pos > size || scan->depth > scan->capacity) {
        return status(diag, OPENTLV_ERR_INVALID_ARG);
    }
    const size_t pos = scan->pos;
    size_t hard = SIZE_MAX, budget = SIZE_MAX;
    const uint8_t *start = input ? input + pos : NULL;
    opentlv_format_diagnostic_t field = {0};
    if (scan->depth) {
        const opentlv_read_frame_t *parent = &scan->frames[scan->depth - 1];
        hard = parent->hard_end;
        budget = parent->budget_end;
        if (parent->indefinite) {
            size_t trailer;
            const size_t available = earlier(size, earlier(hard, budget)) - pos;
            const opentlv_result_t code =
                format->stream->trailer(start, available, &trailer, &field);
            if (code != OPENTLV_OK) {
                return field_result(diag, field, pos, hard, budget);
            }
            if (trailer) {
                close_frame(input, scan, parent, trailer, event, item);
                return status(diag, OPENTLV_OK);
            }
            if (format->limits.max_value_octets < SIZE_MAX - parent->value_begin) {
                budget =
                    earlier(budget, parent->value_begin + (size_t)format->limits.max_value_octets);
            }
        } else if (pos == parent->value_end) {
            close_frame(input, scan, parent, 0, event, item);
            return status(diag, OPENTLV_OK);
        }
    } else if (pos == size) {
        return status(diag, OPENTLV_END);
    }

    const size_t limit = earlier(size, earlier(hard, budget));
    opentlv_header_t *header = &scan->header;
    if (!header->length_size) {
        const opentlv_result_t code =
            format->stream->header(&format->limits, start, limit - pos, header, &field);
        if (code != OPENTLV_OK) {
            return field_result(diag, field, pos, hard, budget);
        }
    }
    const size_t tag = header->tag_size;
    const size_t prefix = tag + header->length_size;
    const size_t begin = pos + prefix;
    const uint64_t count = header->count;
    const size_t available = limit - begin;
    if (count > UINT64_MAX - begin) {
        return value_error(diag, OPENTLV_ERR_OVERFLOW, begin, count, available);
    }
    if (count > format->limits.max_value_octets || (budget != SIZE_MAX && count > budget - begin)) {
        return value_error(diag, OPENTLV_ERR_LIMIT, begin, count, available);
    }
    if (hard != SIZE_MAX && count > hard - begin) {
        return value_error(diag, OPENTLV_ERR_NESTING, begin, count, available);
    }
#if SIZE_MAX < UINT64_MAX
    if (count > SIZE_MAX - begin) {
        return value_error(diag, OPENTLV_ERR_NATIVE_SIZE, begin, count, available);
    }
#endif
    const int indefinite = header->form == OPENTLV_FORM_INDEFINITE;
    const int descend =
        header->kind == OPENTLV_KIND_CONSTRUCTED && (indefinite || !opaque_definite);
    if (!descend && count > available) {
        return value_error(diag, OPENTLV_ERR_TRUNCATED, begin, count, available);
    }
    const opentlv_tag_t raw = {start, tag};
    if (classifier && classifier->classify) {
        opentlv_kind_t kind;
        const opentlv_result_t code = opentlv_classifier_classify(classifier, &raw, &kind);
        if (code != OPENTLV_OK || kind != header->kind) {
            return status(diag, code == OPENTLV_OK ? OPENTLV_ERR_INVALID_ARG : code);
        }
    }
    const size_t depth = scan->depth;
    if (descend && (depth == scan->capacity || depth >= format->limits.max_depth)) {
        return status(diag, OPENTLV_ERR_DEPTH);
    }
    const size_t end = begin + (size_t)count;
    const opentlv_value_t value = {count <= available ? input + begin : NULL,
                                   count <= available ? count : 0};
    const opentlv_element_t element = {raw, value};
    *item = (opentlv_decoded_t){{indefinite ? 0 : end - pos, prefix, end - pos, 0, tag, tag,
                                 header->length_size, 1, header->kind},
                                element,
                                {start + tag, header->length_size},
                                header->form};
    if (descend) {
        scan->frames[depth] = (opentlv_read_frame_t){
            element, pos, end, end, indefinite ? hard : end, budget, begin, indefinite};
        ++scan->depth;
    }
    *event = (opentlv_event_t){descend ? OPENTLV_EVENT_KIND_BEGIN : OPENTLV_EVENT_KIND_ELEMENT,
                               depth, pos, element};
    scan->pos = descend ? begin : end;
    scan->header = (opentlv_header_t){0};
    return status(diag, OPENTLV_OK);
}

opentlv_result_t opentlv_format_decode_with_workspace(const opentlv_format_t *format,
                                                      const uint8_t *input, size_t size,
                                                      opentlv_read_frame_t *frames, size_t capacity,
                                                      opentlv_decoded_t *item,
                                                      opentlv_format_diagnostic_t *diag)
{
    if (!format || !item || (!frames && capacity)) {
        return status(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (!format->stream) {
        return opentlv_format_decode(format, input, size, item, diag);
    }
    opentlv_scan_t scan = {frames, capacity, 0, 0, {0}};
    opentlv_event_t event;
    opentlv_decoded_t candidate;
    do {
        const opentlv_result_t code = opentlv_format_scan_event(format, input, size, &scan, NULL, 1,
                                                                &event, &candidate, diag);
        if (code != OPENTLV_OK) {
            return code;
        }
    } while (scan.depth);
    *item = candidate;
    return OPENTLV_OK;
}
