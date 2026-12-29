// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_DETAIL_FORMAT_IO_H
#define OPENTLV_IO_DETAIL_FORMAT_IO_H

#include "opentlv/io/format_io.h"
#if !defined(OPENTLV_LINKED_FORMAT_IO) || defined(OPENTLV_DEFINE_FORMAT_IO)
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

OPENTLV_DETAIL_IO_INLINE void opentlv_detail_set_status(opentlv_format_diagnostic_t *diag,
                                                        opentlv_result_t code)
{
    if (diag) {
        const opentlv_format_diagnostic_t cleared = {
            code, OPENTLV_DIAGNOSTIC_FIELD_NONE, 0, 0, 0, 0, 0, 0};
        *diag = cleared;
    }
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_report(opentlv_format_diagnostic_t *diag, opentlv_result_t code)
{
    opentlv_detail_set_status(diag, code);
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_require_capability(const opentlv_format_t *format, unsigned capability)
{
    if (!format) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!format->ops) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return (format->capabilities & capability) ? OPENTLV_OK : OPENTLV_ERR_UNSUPPORTED;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t opentlv_detail_require_structure(
    const opentlv_format_t *format, unsigned capability, const opentlv_classifier_t *policy)
{
    const opentlv_result_t code = opentlv_detail_require_capability(format, capability);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (policy ? !policy->classify : !(format->capabilities & OPENTLV_FORMAT_CAPABILITY_CLASSIFY)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_decode_at(const opentlv_format_reader_t *input, size_t limit,
                         opentlv_decoded_t *item, opentlv_format_diagnostic_t *diag)
{
    if (limit > input->size || input->pos > limit) {
        opentlv_detail_set_status(diag, OPENTLV_ERR_INVALID_ARG);
        return OPENTLV_ERR_INVALID_ARG;
    }
    const uint8_t *start = input->data;
    if (start) {
        start += input->pos;
    }
    const opentlv_result_t code =
        opentlv_format_decode(&input->format, start, limit - input->pos, item, diag);
    if (diag && diag->has_offset) {
        diag->offset += input->pos;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_reader_init(opentlv_format_reader_t *reader, const uint8_t *data, size_t size,
                           const opentlv_format_t *format)
{
    if (!reader || (!data && size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code =
        opentlv_detail_require_capability(format, OPENTLV_FORMAT_CAPABILITY_DECODE);
    if (code == OPENTLV_OK) {
        memset(reader, 0, sizeof(*reader));
        reader->data = data;
        reader->size = size;
        reader->format = *format;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_reader_next(
    opentlv_format_reader_t *reader, opentlv_decoded_t *item, opentlv_format_diagnostic_t *diag)
{
    if (!reader) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (reader->format.stream) {
        if (!item) {
            return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
        }
        opentlv_event_t event;
        opentlv_decoded_t candidate;
        do {
            const opentlv_result_t code =
                opentlv_format_scan_event(&reader->format, reader->data, reader->size,
                                          &reader->scan, NULL, 1, &event, &candidate, diag);
            if (code != OPENTLV_OK) {
                return code;
            }
        } while (reader->scan.depth);
        *item = candidate;
        reader->pos = reader->scan.pos;
        return OPENTLV_OK;
    }
    const opentlv_result_t code = opentlv_detail_decode_at(reader, reader->size, item, diag);
    if (code == OPENTLV_OK) {
        reader->pos += item->framing.extent;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_reader_init(
    opentlv_format_tree_reader_t *reader, const uint8_t *data, size_t size,
    const opentlv_format_t *format, const opentlv_classifier_t *classifier,
    opentlv_read_frame_t *frames, size_t capacity)
{
    if (!reader || (!frames && capacity) || (!data && size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code = opentlv_detail_require_structure(
        format, OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ, classifier);
    if (code == OPENTLV_OK) {
        const opentlv_classifier_t empty = {NULL, NULL};
        memset(reader, 0, sizeof(*reader));
        reader->input.data = data;
        reader->input.size = size;
        reader->input.format = *format;
        reader->classifier = classifier ? *classifier : empty;
        reader->frames = frames;
        reader->capacity = capacity;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_reader_next(
    opentlv_format_tree_reader_t *reader, opentlv_event_t *event, opentlv_format_diagnostic_t *diag)
{
    if (!reader || !event || (!reader->frames && reader->capacity)) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    const size_t depth = reader->depth;
    if (depth > reader->capacity) {
        return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
    }
    if (reader->input.format.stream) {
        opentlv_scan_t scan = {reader->frames, reader->capacity, depth, reader->input.pos,
                               reader->header};
        reader->skipping = 0;
        const opentlv_result_t code = opentlv_format_scan_event(
            &reader->input.format, reader->input.data, reader->input.size, &scan,
            &reader->classifier, 0, event, &reader->observation, diag);
        reader->header = scan.header;
        reader->input.pos = scan.pos;
        reader->depth = scan.depth;
        return code;
    }
    const size_t pos = reader->input.pos;
    size_t limit = reader->input.size;
    if (depth) {
        const opentlv_read_frame_t *frame = &reader->frames[depth - 1];
        limit = frame->value_end;
        if (pos == limit) {
            const opentlv_event_t next = {OPENTLV_EVENT_KIND_END, depth - 1, frame->start,
                                          frame->element};
            *event = next;
            reader->input.pos = frame->end;
            --reader->depth;
            return opentlv_detail_report(diag, OPENTLV_OK);
        }
    }

    opentlv_read_frame_t *frame = depth < reader->capacity ? &reader->frames[depth] : NULL;
    opentlv_decoded_t item;
    opentlv_result_t code = opentlv_detail_decode_at(&reader->input, limit, &item, diag);
    if (code == OPENTLV_ERR_TRUNCATED && depth) {
        if (diag) {
            diag->result = OPENTLV_ERR_NESTING;
        }
        return OPENTLV_ERR_NESTING;
    }
    if (code != OPENTLV_OK) {
        return code;
    }

    opentlv_kind_t kind = item.framing.kind;
    if (reader->classifier.classify) {
        code = opentlv_classifier_classify(&reader->classifier, &item.element.tag, &kind);
        if (code != OPENTLV_OK) {
            return opentlv_detail_report(diag, code);
        }
        if (item.framing.has_kind && kind != item.framing.kind) {
            return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
        }
    }
    const size_t end = pos + item.framing.extent;
    if (kind == OPENTLV_KIND_CONSTRUCTED) {
        if (!frame) {
            return opentlv_detail_report(diag, OPENTLV_ERR_DEPTH);
        }
        const opentlv_read_frame_t opened = {
            item.element, pos, pos + item.framing.value_end, end, 0, 0, 0, 0};
        *frame = opened;
        ++reader->depth;
        reader->input.pos = pos + item.framing.value_begin;
        const opentlv_event_t next = {OPENTLV_EVENT_KIND_BEGIN, depth, pos, item.element};
        *event = next;
    } else {
        reader->input.pos = end;
        const opentlv_event_t next = {OPENTLV_EVENT_KIND_ELEMENT, depth, pos, item.element};
        *event = next;
    }
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_skip_diagnostic(opentlv_format_tree_reader_t *reader,
                                           opentlv_format_diagnostic_t *diag)
{
    if (!reader) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (!reader->depth || reader->depth > reader->capacity || !reader->frames) {
        return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
    }
    const opentlv_read_frame_t *parent = &reader->frames[reader->depth - 1];
    if (!reader->input.format.stream) {
        reader->input.pos = parent->value_end;
        return opentlv_detail_report(diag, OPENTLV_OK);
    }
    opentlv_scan_t *saved = &reader->input.scan;
    if (!saved->capacity) {
        return opentlv_detail_report(diag, OPENTLV_ERR_DEPTH);
    }
    if (!reader->skipping) {
        saved->frames[0] = *parent;
        saved->pos = reader->input.pos;
        saved->depth = 1;
        saved->header = reader->header;
        reader->skipping = 1;
    }
    opentlv_scan_t scan = *saved;
    const size_t base_depth = reader->depth - 1;
    const size_t depth_limit = reader->input.format.limits.max_depth;
    const size_t usable =
        (reader->capacity < depth_limit ? reader->capacity : depth_limit) - base_depth;
    if (usable < scan.capacity) {
        scan.capacity = usable;
    }
    for (;;) {
        const size_t before = scan.pos;
        opentlv_decoded_t item;
        opentlv_event_t event;
        const opentlv_result_t code =
            opentlv_format_scan_event(&reader->input.format, reader->input.data, reader->input.size,
                                      &scan, &reader->classifier, 0, &event, &item, diag);
        saved->header = scan.header;
        saved->depth = scan.depth;
        saved->pos = scan.pos;
        if (code != OPENTLV_OK) {
            return code;
        }
        if (!scan.depth) {
            reader->input.pos = before;
            memset(&reader->header, 0, sizeof(reader->header));
            reader->skipping = 0;
            return OPENTLV_OK;
        }
    }
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_skip(opentlv_format_tree_reader_t *reader)
{
    return opentlv_format_tree_reader_skip_diagnostic(reader, NULL);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_reader_init_workspace(
    opentlv_format_reader_t *reader, const uint8_t *data, size_t size,
    const opentlv_format_t *format, opentlv_read_frame_t *scratch, size_t capacity)
{
    if (!scratch && capacity) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code = opentlv_format_reader_init(reader, data, size, format);
    if (code == OPENTLV_OK) {
        reader->scan.frames = scratch;
        reader->scan.capacity = capacity;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_init_workspace(opentlv_format_tree_reader_t *reader, const uint8_t *data,
                                          size_t size, const opentlv_format_t *format,
                                          const opentlv_classifier_t *classifier,
                                          opentlv_read_frame_t *frames, size_t capacity,
                                          opentlv_read_frame_t *scratch, size_t scratch_capacity)
{
    if (!scratch && scratch_capacity) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code =
        opentlv_format_tree_reader_init(reader, data, size, format, classifier, frames, capacity);
    if (code == OPENTLV_OK) {
        reader->input.scan.frames = scratch;
        reader->input.scan.capacity = scratch_capacity;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_reader_extend(opentlv_format_reader_t *reader, size_t size)
{
    if (!reader || (!reader->data && size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (size < reader->size) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    reader->size = size;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_extend(opentlv_format_tree_reader_t *reader, size_t size)
{
    return opentlv_format_reader_extend(reader ? &reader->input : NULL, size);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_writer_init_workspace(
    opentlv_format_writer_t *writer, uint8_t *data, size_t capacity, const opentlv_format_t *format,
    opentlv_read_frame_t *scratch, size_t scratch_capacity)
{
    if (!writer || (!data && capacity) || (!scratch && scratch_capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code =
        opentlv_detail_require_capability(format, OPENTLV_FORMAT_CAPABILITY_EMIT);
    if (code == OPENTLV_OK) {
        const opentlv_format_writer_t next = {data,    capacity, 0,
                                              *format, scratch,  scratch_capacity};
        *writer = next;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_write_form(opentlv_format_writer_t *writer, const opentlv_element_t *element,
                                 const opentlv_form_t *form, opentlv_format_diagnostic_t *diag)
{
    if (!writer) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    if (writer->pos > writer->capacity) {
        return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
    }
    size_t written = 0;
    uint8_t *dest = writer->data ? writer->data + writer->pos : NULL;
    const opentlv_result_t code = opentlv_format_encode_form(
        &writer->format, element, NULL, form, writer->scratch, writer->scratch_capacity, dest,
        writer->capacity - writer->pos, &written, diag);
    if (code == OPENTLV_OK) {
        writer->pos += written;
    } else if (diag && diag->has_offset) {
        diag->offset += writer->pos;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_writer_init(
    opentlv_format_writer_t *writer, uint8_t *data, size_t capacity, const opentlv_format_t *format)
{
    return opentlv_format_writer_init_workspace(writer, data, capacity, format, NULL, 0);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_write(opentlv_format_writer_t *writer, const opentlv_element_t *element,
                            opentlv_format_diagnostic_t *diag)
{
    return opentlv_format_writer_write_form(writer, element, NULL, diag);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_extend(opentlv_format_writer_t *writer, size_t capacity)
{
    if (!writer || (!writer->data && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (capacity < writer->capacity) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    writer->capacity = capacity;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_writer_extend(opentlv_format_tree_writer_t *writer, size_t capacity)
{
    return opentlv_format_writer_extend(writer ? &writer->output : NULL, capacity);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_init(
    opentlv_format_tree_writer_t *writer, uint8_t *data, size_t capacity,
    const opentlv_format_t *format, const opentlv_classifier_t *classifier,
    opentlv_write_frame_t *frames, size_t frame_capacity)
{
    if (!writer || (!frames && frame_capacity) || (!data && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code = opentlv_detail_require_structure(
        format, OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN, classifier);
    if (code == OPENTLV_OK) {
        const opentlv_classifier_t empty = {NULL, NULL};
        const opentlv_format_tree_writer_t next = {{data, capacity, 0, *format, NULL, 0},
                                                   classifier ? *classifier : empty,
                                                   frames,
                                                   frame_capacity,
                                                   0};
        *writer = next;
    }
    return code;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_writer_state(const opentlv_format_tree_writer_t *writer)
{
    if (!writer || (!writer->frames && writer->capacity) ||
        (!writer->output.data && writer->output.capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!writer->output.format.ops || writer->depth > writer->capacity ||
        writer->output.pos > writer->output.capacity) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_IO_INLINE opentlv_result_t
opentlv_detail_close_frame(opentlv_format_tree_writer_t *writer)
{
    opentlv_format_writer_t *output = &writer->output;
    if (!writer->depth) {
        return output->format.stream ? OPENTLV_ERR_NESTING : OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_write_frame_t *frame = &writer->frames[writer->depth - 1];
    if (output->format.stream) {
        if (frame->measured && output->pos != frame->limit) {
            return OPENTLV_ERR_NESTING;
        }
        if (frame->trailer) {
            output->format.stream->write_trailer(output->data + output->pos);
            output->pos += frame->trailer;
        }
        --writer->depth;
        return OPENTLV_OK;
    }
    if (frame->measured) {
        if (output->pos != frame->limit) {
            return OPENTLV_ERR_INVALID_LENGTH;
        }
        output->pos = frame->end;
    } else {
        const opentlv_result_t code = opentlv_detail_finish_reservation(
            &output->format, output->data + frame->start, output->pos - frame->value_begin);
        if (code != OPENTLV_OK) {
            return code;
        }
    }
    --writer->depth;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_write_form(
    opentlv_format_tree_writer_t *writer, const opentlv_event_t *event, const opentlv_form_t *form,
    const opentlv_size_t *value_size, opentlv_format_diagnostic_t *diag)
{
    if (!event) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    opentlv_result_t code = opentlv_detail_writer_state(writer);
    if (code != OPENTLV_OK) {
        return opentlv_detail_report(diag, code);
    }
    const int begin = event->kind == OPENTLV_EVENT_KIND_BEGIN;
    if ((!begin && value_size) || (event->kind == OPENTLV_EVENT_KIND_END && form)) {
        return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
    }
    if (event->kind == OPENTLV_EVENT_KIND_END) {
        return opentlv_detail_report(diag, opentlv_detail_close_frame(writer));
    }
    if (!begin && event->kind != OPENTLV_EVENT_KIND_ELEMENT) {
        return opentlv_detail_report(diag, OPENTLV_ERR_INVALID_ARG);
    }
    opentlv_format_writer_t *output = &writer->output;
    if (begin && !value_size && (!form || *form == OPENTLV_FORM_DEFINITE) &&
        !(output->format.capabilities & OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN)) {
        return opentlv_detail_report(diag, OPENTLV_ERR_UNSUPPORTED);
    }
    const opentlv_tag_t *tag = &event->element.tag;
    const opentlv_kind_t role = begin ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    const opentlv_size_t value = begin ? (value_size ? *value_size : 0) : event->element.value.size;
    opentlv_measurement_t sizes;
    if (!begin && !event->element.value.data && value) {
        return opentlv_detail_report(diag, OPENTLV_ERR_NULL_ARG);
    }
    code = opentlv_format_measure_form(&output->format, tag, value, &role, form, &sizes);
    if (code != OPENTLV_OK) {
        return opentlv_detail_report(diag, code);
    }
    if (writer->classifier.classify) {
        opentlv_kind_t kind;
        code = opentlv_classifier_classify(&writer->classifier, tag, &kind);
        if (code != OPENTLV_OK || kind != role) {
            return opentlv_detail_report(diag, code != OPENTLV_OK ? code : OPENTLV_ERR_INVALID_ARG);
        }
    }
    if (begin && (writer->depth == writer->capacity ||
                  (output->format.stream && writer->depth >= output->format.limits.max_depth))) {
        return opentlv_detail_report(diag, OPENTLV_ERR_DEPTH);
    }
    const opentlv_size_t logical = sizes.prefix + value + sizes.trailer;
    const size_t pos = output->pos;
    size_t limit = SIZE_MAX;
    size_t reserved = 0;
    opentlv_result_t limit_error = OPENTLV_ERR_NATIVE_SIZE;
    if (writer->depth) {
        const opentlv_write_frame_t *parent = &writer->frames[writer->depth - 1];
        limit = parent->limit;
        reserved = parent->reserved;
        limit_error = parent->limit_error;
    }
    if (pos > limit || logical > limit - pos) {
        return opentlv_detail_report(diag, limit_error);
    }
    /* Every outstanding ancestor trailer is outside this event's extent. */
    const size_t total = (size_t)logical;
    const size_t required = total + reserved;
    if (required > output->capacity - pos) {
        if (diag) {
            const opentlv_format_diagnostic_t next = {OPENTLV_ERR_BUFFER_TOO_SHORT,
                                                      OPENTLV_DIAGNOSTIC_FIELD_ELEMENT,
                                                      1,
                                                      1,
                                                      1,
                                                      pos,
                                                      required,
                                                      output->capacity - pos};
            *diag = next;
        }
        return OPENTLV_ERR_BUFFER_TOO_SHORT;
    }
    uint8_t *dest = output->data + pos;
    if (output->format.stream) {
        output->format.stream->write_prefix(tag, &sizes, dest);
    } else {
        code = opentlv_detail_emit_checked(&output->format,
                                           opentlv_detail_format_context(&output->format), tag,
                                           &role, &sizes, dest, total);
        if (code != OPENTLV_OK) {
            return opentlv_detail_report(diag, code);
        }
    }
    const size_t prefix = (size_t)sizes.prefix;
    if (begin) {
        const size_t first = pos + prefix;
        const size_t trailer = output->format.stream ? (size_t)sizes.trailer : 0;
        limit -= trailer;
        if (value_size) {
            limit = first + (size_t)value;
            limit_error = output->format.stream ? OPENTLV_ERR_NESTING : OPENTLV_ERR_INVALID_LENGTH;
        } else {
            const opentlv_size_t maximum = output->format.stream
                                               ? output->format.limits.max_value_octets
                                               : opentlv_detail_reservation_limit(&output->format);
            if (maximum < limit - first) {
                limit = first + (size_t)maximum;
                limit_error =
                    output->format.stream ? OPENTLV_ERR_LIMIT : OPENTLV_ERR_INVALID_LENGTH;
            }
        }
        const opentlv_write_frame_t next = {
            pos,        first, limit, pos + total, value_size != NULL, trailer, reserved + trailer,
            limit_error};
        writer->frames[writer->depth++] = next;
        output->pos = first;
    } else {
        if (value) {
            memcpy(dest + prefix, event->element.value.data, (size_t)value);
        }
        output->pos += total;
    }
    return opentlv_detail_report(diag, OPENTLV_OK);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_write(
    opentlv_format_tree_writer_t *writer, const opentlv_event_t *event,
    const opentlv_size_t *value_size, opentlv_format_diagnostic_t *diag)
{
    return opentlv_format_tree_writer_write_form(writer, event, NULL, value_size, diag);
}

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_writer_finish(const opentlv_format_tree_writer_t *writer)
{
    const opentlv_result_t code = opentlv_detail_writer_state(writer);
    if (code != OPENTLV_OK) {
        return code;
    }
    return writer->depth ? OPENTLV_ERR_INVALID_ARG : OPENTLV_OK;
}

#ifdef __cplusplus
}
#endif
#endif /* cursor definitions */
#endif /* OPENTLV_IO_DETAIL_FORMAT_IO_H */
