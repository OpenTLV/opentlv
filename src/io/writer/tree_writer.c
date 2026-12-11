// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/io/writer/tree_writer.h"
#include "opentlv/io/writer/writer.h"
#include "../internal/diagnostic.h"

OPENTLV_NODISCARD static opentlv_result_t check_cursor(const opentlv_tree_writer_t *writer)
{
    if (!writer || (!writer->data && writer->capacity != 0) ||
        (!writer->frames && writer->frame_capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (writer->pos > writer->capacity || writer->depth > writer->frame_capacity) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return OPENTLV_OK;
}

/* Bound the frame before using its start for subtraction or a backpatch. */
OPENTLV_NODISCARD static opentlv_result_t open_value_size(const opentlv_tree_writer_t *writer,
                                                          size_t start, size_t header,
                                                          size_t *value_size)
{
    if (start > writer->pos || writer->pos - start < header) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *value_size = writer->pos - start - header;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static opentlv_result_t tree_writer_close_element(opentlv_tree_writer_t *writer)
{
    if (writer->depth == 0) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    size_t header;
    opentlv_result_t result = opentlv_fixed_format_header_size(&writer->format, &header);
    if (result != OPENTLV_OK) {
        return result;
    }
    const size_t start = writer->frames[writer->depth - 1].start;
    size_t length;
    result = open_value_size(writer, start, header, &length);
    if (result != OPENTLV_OK) {
        return result;
    }
    size_t written;
    result = opentlv_fixed_length_write(&writer->format.length, length,
                                        writer->data + start + writer->format.identifier.size,
                                        writer->format.length.size, &written);
    if (result == OPENTLV_OK) {
        --writer->depth;
    }
    return result;
}

/* All open values use the same length width. The outermost contains every
 * other open value, so bounding its growth also guarantees every END fits.
 */
OPENTLV_NODISCARD static opentlv_result_t check_growth(const opentlv_tree_writer_t *writer,
                                                       size_t header, size_t required)
{
    size_t length;
    const opentlv_result_t result =
        open_value_size(writer, writer->frames[0].start, header, &length);
    if (result != OPENTLV_OK) {
        return result;
    }
    const opentlv_size_t limit = OPENTLV_SIZE_MAX >> (8 * (8 - writer->format.length.size));
    if (required > limit || length > limit - required) {
        return OPENTLV_ERR_INVALID_LENGTH;
    }
    return OPENTLV_OK;
}

opentlv_result_t opentlv_tree_writer_init(opentlv_tree_writer_t *writer, uint8_t *data,
                                          size_t capacity, const opentlv_fixed_format_t *format,
                                          const opentlv_classifier_t *classifier,
                                          opentlv_frame_t *frames, size_t frame_capacity)
{
    if (!writer || (!data && capacity != 0) || !classifier || !classifier->classify ||
        (!frames && frame_capacity != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t header;
    const opentlv_result_t result = opentlv_fixed_format_header_size(format, &header);
    if (result == OPENTLV_OK) {
        const opentlv_tree_writer_t initial = {data,   capacity,       0, *format, *classifier,
                                               frames, frame_capacity, 0};
        *writer = initial;
    }
    return result;
}

opentlv_result_t opentlv_tree_writer_write(opentlv_tree_writer_t *writer,
                                           const opentlv_event_t *event)
{
    return opentlv_tree_writer_write_with_diagnostic(writer, event, NULL);
}

opentlv_result_t opentlv_tree_writer_write_with_diagnostic(opentlv_tree_writer_t *writer,
                                                           const opentlv_event_t *event,
                                                           opentlv_diagnostic_t *diagnostic)
{
    if (!event) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_NULL_ARG);
    }
    opentlv_result_t result = check_cursor(writer);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    if (event->kind == OPENTLV_EVENT_KIND_END) {
        return opentlv_diagnostic_report(diagnostic, tree_writer_close_element(writer));
    }
    const int begin = event->kind == OPENTLV_EVENT_KIND_BEGIN;
    if (!begin && event->kind != OPENTLV_EVENT_KIND_ELEMENT) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_INVALID_ARG);
    }
    opentlv_element_t element = {event->element.tag, {NULL, 0}};
    if (!begin) {
        element.value = event->element.value;
    }
    size_t required;
    result = opentlv_fixed_format_element_size(&writer->format, &element, &required);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    opentlv_kind_t kind;
    result = opentlv_classifier_classify(&writer->classifier, &element.tag, &kind);
    if (result != OPENTLV_OK) {
        return opentlv_diagnostic_report(diagnostic, result);
    }
    if (begin != (kind == OPENTLV_KIND_CONSTRUCTED)) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_INVALID_ARG);
    }
    if (begin && writer->depth == writer->frame_capacity) {
        return opentlv_diagnostic_report(diagnostic, OPENTLV_ERR_DEPTH);
    }
    if (writer->depth != 0) {
        result = check_growth(writer, required - (size_t)element.value.size, required);
        if (result != OPENTLV_OK) {
            return opentlv_diagnostic_report(diagnostic, result);
        }
    }

    /* A BEGIN is initially encoded as an empty element. The flat writer
     * checks output space and appends the bytes without staging the payload.
     */
    opentlv_writer_t flat = {writer->data, writer->capacity, writer->pos, writer->format};
    result = opentlv_writer_write_with_diagnostic(&flat, &element, diagnostic);
    if (result == OPENTLV_OK) {
        if (begin) {
            writer->frames[writer->depth++] = (opentlv_frame_t){writer->pos, 0};
        }
        writer->pos = flat.pos;
    }
    return result;
}

opentlv_result_t opentlv_tree_writer_finish(const opentlv_tree_writer_t *writer)
{
    const opentlv_result_t result = check_cursor(writer);
    if (result != OPENTLV_OK) {
        return result;
    }
    return writer->depth == 0 ? OPENTLV_OK : OPENTLV_ERR_INVALID_ARG;
}
