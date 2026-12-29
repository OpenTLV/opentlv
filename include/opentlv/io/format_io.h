// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_IO_FORMAT_IO_H
#define OPENTLV_IO_FORMAT_IO_H

#include "opentlv/core/format.h"
#include "opentlv/core/detail/framing.h"

#if defined(OPENTLV_LINKED_FORMAT_IO) || defined(OPENTLV_DEFINE_FORMAT_IO)
#ifndef OPENTLV_FORMAT_IO_API
#define OPENTLV_FORMAT_IO_API
#endif
/* The compiled entry points have distinct C symbols so header-defined C++
 * functions in another translation unit cannot interpose on these calls. */
#define opentlv_format_writer_init_workspace opentlv_linked_format_writer_init_workspace
#define opentlv_format_writer_write_form opentlv_linked_format_writer_write_form
#define opentlv_format_tree_writer_write_form opentlv_linked_format_tree_writer_write_form
#define opentlv_format_writer_extend opentlv_linked_format_writer_extend
#define opentlv_format_tree_writer_extend opentlv_linked_format_tree_writer_extend
#define opentlv_format_reader_init_workspace opentlv_linked_format_reader_init_workspace
#define opentlv_format_tree_reader_init_workspace opentlv_linked_format_tree_reader_init_workspace
#define opentlv_format_reader_extend opentlv_linked_format_reader_extend
#define opentlv_format_tree_reader_extend opentlv_linked_format_tree_reader_extend
#define opentlv_format_tree_reader_skip_diagnostic opentlv_linked_format_tree_reader_skip_diagnostic
#define opentlv_format_reader_init opentlv_linked_format_reader_init
#define opentlv_format_reader_next opentlv_linked_format_reader_next
#define opentlv_format_writer_init opentlv_linked_format_writer_init
#define opentlv_format_writer_write opentlv_linked_format_writer_write
#define opentlv_format_tree_reader_init opentlv_linked_format_tree_reader_init
#define opentlv_format_tree_reader_next opentlv_linked_format_tree_reader_next
#define opentlv_format_tree_reader_skip opentlv_linked_format_tree_reader_skip
#define opentlv_format_tree_writer_init opentlv_linked_format_tree_writer_init
#define opentlv_format_tree_writer_write opentlv_linked_format_tree_writer_write
#define opentlv_format_tree_writer_finish opentlv_linked_format_tree_writer_finish
#define OPENTLV_DETAIL_CURSOR_API OPENTLV_FORMAT_IO_API
#else
#define OPENTLV_DETAIL_CURSOR_API OPENTLV_DETAIL_IO_INLINE
#endif

/** @file
 * @brief Allocation-free flat and structural cursors over a generic format.
 * @ingroup io
 * Initialize before use and treat members as read-only. Cursors copy the format
 * and classifier and borrow their contexts, bytes and any exclusive frames.
 * Keep borrowed input immutable while using a published view. Keep outputs,
 * live workspace, configuration and source views disjoint from write spans.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct opentlv_format_reader {
    const uint8_t *data;
    size_t size;
    size_t pos;
    opentlv_format_t format;
    opentlv_scan_t scan;
} opentlv_format_reader_t;

typedef struct opentlv_format_writer {
    uint8_t *data;
    size_t capacity;
    size_t pos;
    opentlv_format_t format;
    opentlv_read_frame_t *scratch;
    size_t scratch_capacity;
} opentlv_format_writer_t;

typedef struct opentlv_format_tree_reader {
    opentlv_format_reader_t input;
    opentlv_classifier_t classifier;
    opentlv_read_frame_t *frames;
    size_t capacity;
    size_t depth;
    opentlv_header_t header;
    opentlv_decoded_t observation; /**< Last published streaming event, relative to its tag. */
    int skipping;
} opentlv_format_tree_reader_t;

typedef struct opentlv_format_tree_writer {
    opentlv_format_writer_t output;
    opentlv_classifier_t classifier;
    opentlv_write_frame_t *frames;
    size_t capacity;
    size_t depth;
} opentlv_format_tree_writer_t;

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_writer_init_workspace(
    opentlv_format_writer_t *writer, uint8_t *data, size_t capacity, const opentlv_format_t *format,
    opentlv_read_frame_t *scratch, size_t scratch_capacity);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_write_form(opentlv_format_writer_t *writer, const opentlv_element_t *element,
                                 const opentlv_form_t *form, opentlv_format_diagnostic_t *diag);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_write_form(
    opentlv_format_tree_writer_t *writer, const opentlv_event_t *event, const opentlv_form_t *form,
    const opentlv_size_t *value_size, opentlv_format_diagnostic_t *diag);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_extend(opentlv_format_writer_t *writer, size_t capacity);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_writer_extend(opentlv_format_tree_writer_t *writer, size_t capacity);

/** Scratch is exclusive through reset. Use a separate array for each live cursor. */
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_reader_init_workspace(
    opentlv_format_reader_t *reader, const uint8_t *data, size_t size,
    const opentlv_format_t *format, opentlv_read_frame_t *scratch, size_t capacity);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_init_workspace(opentlv_format_tree_reader_t *reader, const uint8_t *data,
                                          size_t size, const opentlv_format_t *format,
                                          const opentlv_classifier_t *classifier,
                                          opentlv_read_frame_t *frames, size_t capacity,
                                          opentlv_read_frame_t *scratch, size_t scratch_capacity);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_reader_extend(opentlv_format_reader_t *reader, size_t size);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_extend(opentlv_format_tree_reader_t *reader, size_t size);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_skip_diagnostic(opentlv_format_tree_reader_t *reader,
                                           opentlv_format_diagnostic_t *diag);

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_reader_init(opentlv_format_reader_t *reader, const uint8_t *data, size_t size,
                           const opentlv_format_t *format);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_reader_next(opentlv_format_reader_t *reader, opentlv_decoded_t *item,
                           opentlv_format_diagnostic_t *diagnostic);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_init(opentlv_format_writer_t *writer, uint8_t *data, size_t capacity,
                           const opentlv_format_t *format);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_writer_write(opentlv_format_writer_t *writer, const opentlv_element_t *element,
                            opentlv_format_diagnostic_t *diagnostic);

/** The classifier may be null for a format with intrinsic classification. */
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_reader_init(
    opentlv_format_tree_reader_t *reader, const uint8_t *data, size_t size,
    const opentlv_format_t *format, const opentlv_classifier_t *classifier,
    opentlv_read_frame_t *frames, size_t capacity);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_next(opentlv_format_tree_reader_t *reader, opentlv_event_t *event,
                                opentlv_format_diagnostic_t *diagnostic);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_reader_skip(opentlv_format_tree_reader_t *reader);

OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_init(
    opentlv_format_tree_writer_t *writer, uint8_t *data, size_t capacity,
    const opentlv_format_t *format, const opentlv_classifier_t *classifier,
    opentlv_write_frame_t *frames, size_t frame_capacity);
/** For BEGIN, value_size points to the exact child byte budget, or is null
 * to request in-place finalization. ELEMENT and END require a null value_size.
 * BEGIN consumes the tag during this call. END checks the complete child budget.
 * A failed operation preserves position and frames. Output atomicity requires
 * the format emitter to satisfy its post-measurement contract.
 */
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t opentlv_format_tree_writer_write(
    opentlv_format_tree_writer_t *writer, const opentlv_event_t *event,
    const opentlv_size_t *value_size, opentlv_format_diagnostic_t *diagnostic);
OPENTLV_NODISCARD OPENTLV_DETAIL_CURSOR_API opentlv_result_t
opentlv_format_tree_writer_finish(const opentlv_format_tree_writer_t *writer);

#ifdef __cplusplus
}
#endif

#if !defined(OPENTLV_LINKED_FORMAT_IO) || defined(OPENTLV_DEFINE_FORMAT_IO)
#include "opentlv/io/detail/format_io.h"
#endif

#endif /* OPENTLV_IO_FORMAT_IO_H */
