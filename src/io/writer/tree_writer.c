// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/writer/tree_writer.h"
#include "opentlv/io/writer/writer.h"
#include "../internal/diagnostic.h"

static tlv_result_t check_cursor(const tlv_tree_writer_t *writer)
{
    if (!writer || (!writer->data && writer->capacity != 0) ||
        (!writer->frames && writer->frame_capacity != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    if (writer->pos > writer->capacity || writer->depth > writer->frame_capacity) {
        return TLV_ERR_INVALID_ARG;
    }
    return TLV_OK;
}

/* Bound the frame before using its start for subtraction or a backpatch. */
static tlv_result_t open_value_size(const tlv_tree_writer_t *writer, size_t start, size_t header,
                                    size_t *value_size)
{
    if (start > writer->pos || writer->pos - start < header) {
        return TLV_ERR_INVALID_ARG;
    }
    *value_size = writer->pos - start - header;
    return TLV_OK;
}

static tlv_result_t close_element(tlv_tree_writer_t *writer)
{
    if (writer->depth == 0) {
        return TLV_ERR_INVALID_ARG;
    }
    size_t header;
    tlv_result_t result = tlv_fixed_header_size(&writer->format, &header);
    if (result != TLV_OK) {
        return result;
    }
    const size_t start = writer->frames[writer->depth - 1].start;
    size_t length;
    result = open_value_size(writer, start, header, &length);
    if (result != TLV_OK) {
        return result;
    }
    size_t written;
    result = tlv_fixed_length_write(&writer->format.length, length,
                                    writer->data + start + writer->format.identifier.size,
                                    writer->format.length.size, &written);
    if (result == TLV_OK) {
        --writer->depth;
    }
    return result;
}

/* All open values use the same length width. The outermost contains every
 * other open value, so bounding its growth also guarantees every END fits.
 */
static tlv_result_t check_growth(const tlv_tree_writer_t *writer, size_t header, size_t required)
{
    size_t length;
    const tlv_result_t result = open_value_size(writer, writer->frames[0].start, header, &length);
    if (result != TLV_OK) {
        return result;
    }
    const tlv_size_t limit = TLV_SIZE_MAX >> (8 * (8 - writer->format.length.size));
    if (required > limit || length > limit - required) {
        return TLV_ERR_INVALID_LENGTH;
    }
    return TLV_OK;
}

tlv_result_t tlv_tree_writer_init(tlv_tree_writer_t *writer, uint8_t *data, size_t capacity,
                                  const tlv_fixed_format_t *format,
                                  const tlv_classifier_t *classifier, tlv_frame_t *frames,
                                  size_t frame_capacity)
{
    if (!writer || (!data && capacity != 0) || !classifier || !classifier->classify ||
        (!frames && frame_capacity != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    size_t header;
    const tlv_result_t result = tlv_fixed_header_size(format, &header);
    if (result == TLV_OK) {
        const tlv_tree_writer_t initial = {data,   capacity,       0, *format, *classifier,
                                           frames, frame_capacity, 0};
        *writer = initial;
    }
    return result;
}

tlv_result_t tlv_tree_writer_write(tlv_tree_writer_t *writer, const tlv_event_t *event)
{
    return tlv_tree_writer_write_with_diagnostic(writer, event, NULL);
}

tlv_result_t tlv_tree_writer_write_with_diagnostic(tlv_tree_writer_t *writer,
                                                   const tlv_event_t *event,
                                                   tlv_diagnostic_t *diagnostic)
{
    if (!event) {
        return report_result(diagnostic, TLV_ERR_NULL_ARG);
    }
    tlv_result_t result = check_cursor(writer);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    if (event->kind == TLV_EVENT_END) {
        return report_result(diagnostic, close_element(writer));
    }
    const int begin = event->kind == TLV_EVENT_BEGIN;
    if (!begin && event->kind != TLV_EVENT_ELEMENT) {
        return report_result(diagnostic, TLV_ERR_INVALID_ARG);
    }
    tlv_element_t element = {event->element.tag, {NULL, 0}};
    if (!begin) {
        element.value = event->element.value;
    }
    size_t required;
    result = tlv_fixed_element_size(&writer->format, &element, &required);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    tlv_kind_t kind;
    result = tlv_classify(&writer->classifier, &element.tag, &kind);
    if (result != TLV_OK) {
        return report_result(diagnostic, result);
    }
    if (begin != (kind == TLV_KIND_CONSTRUCTED)) {
        return report_result(diagnostic, TLV_ERR_INVALID_ARG);
    }
    if (begin && writer->depth == writer->frame_capacity) {
        return report_result(diagnostic, TLV_ERR_DEPTH);
    }
    if (writer->depth != 0) {
        result = check_growth(writer, required - (size_t)element.value.size, required);
        if (result != TLV_OK) {
            return report_result(diagnostic, result);
        }
    }

    /* A BEGIN is initially encoded as an empty element. The flat writer
     * checks output space and appends the bytes without staging the payload.
     */
    tlv_writer_t flat = {writer->data, writer->capacity, writer->pos, writer->format};
    result = tlv_writer_write_with_diagnostic(&flat, &element, diagnostic);
    if (result == TLV_OK) {
        if (begin) {
            writer->frames[writer->depth++] = (tlv_frame_t){writer->pos, 0};
        }
        writer->pos = flat.pos;
    }
    return result;
}

tlv_result_t tlv_tree_writer_finish(const tlv_tree_writer_t *writer)
{
    const tlv_result_t result = check_cursor(writer);
    if (result != TLV_OK) {
        return result;
    }
    return writer->depth == 0 ? TLV_OK : TLV_ERR_INVALID_ARG;
}
