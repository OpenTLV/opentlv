// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_CORE_FORMAT_H
#define OPENTLV_CORE_FORMAT_H

#include "opentlv/core/diagnostic.h"
#include "opentlv/core/formats/fixed.h"
#include "opentlv/core/length.h"
#include "opentlv/core/structure.h"

/** @file
 * @brief Allocation-free format operations for one bounded element.
 * @ingroup core
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef enum opentlv_format_capability {
    OPENTLV_FORMAT_CAPABILITY_DECODE = 1,
    OPENTLV_FORMAT_CAPABILITY_CLASSIFY = 2,
    OPENTLV_FORMAT_CAPABILITY_MEASURE = 4,
    OPENTLV_FORMAT_CAPABILITY_EMIT = 8,
    OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ = 16,
    OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN = 32,
    /** Built-in Fixed TLV can finalize its length in place. Custom init rejects this flag. */
    OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN = 64,
    OPENTLV_FORMAT_CAPABILITY_SIZE_PRESERVING = 128
} opentlv_format_capability_t;

/** Native half-open intervals relative to the beginning of the input.
 * A zero length_size and length_offset denote an absent raw length field.
 * has_kind must be one for intrinsically classified formats and zero otherwise.
 */
typedef struct opentlv_framing {
    size_t extent;
    size_t value_begin;
    size_t value_end;
    size_t tag_offset;
    size_t tag_size;
    size_t length_offset;
    size_t length_size;
    int has_kind;
    opentlv_kind_t kind;
} opentlv_framing_t;

typedef enum opentlv_form { OPENTLV_FORM_DEFINITE = 0, OPENTLV_FORM_INDEFINITE = 1 } opentlv_form_t;

/** On a streaming BEGIN, form indicates whether a declared count is present.
 * For definite form that count is framing.value_end - framing.value_begin.
 * A complete observation has trailer interval [framing.value_end, framing.extent).
 */
typedef struct opentlv_decoded {
    opentlv_framing_t framing;
    opentlv_element_t element;
    opentlv_length_t length;
    opentlv_form_t form;
} opentlv_decoded_t;

/** Logical sizes can be measured without supplying native payload storage. */
typedef struct opentlv_measurement {
    opentlv_size_t prefix;
    opentlv_size_t value;
    opentlv_size_t trailer;
} opentlv_measurement_t;

/** Relative input diagnostic. Each presence flag is zero or one.
 * A callback receives a zeroed diagnostic when the caller requests details.
 * Core supplies result. With field NONE, all three quantities are absent.
 */
typedef struct opentlv_format_diagnostic {
    opentlv_result_t result;
    opentlv_diagnostic_field_t field;
    int has_offset;
    int has_required;
    int has_available;
    size_t offset;
    opentlv_size_t required;
    opentlv_size_t available;
} opentlv_format_diagnostic_t;

typedef opentlv_result_t (*opentlv_format_validate_fn_t)(const void *context);
typedef opentlv_result_t (*opentlv_format_decode_fn_t)(const void *context, const uint8_t *input,
                                                       size_t size, opentlv_framing_t *framing,
                                                       opentlv_format_diagnostic_t *diagnostic);
typedef opentlv_result_t (*opentlv_format_classify_fn_t)(const void *context,
                                                         const opentlv_tag_t *tag,
                                                         opentlv_kind_t *kind);
typedef opentlv_result_t (*opentlv_format_measure_fn_t)(const void *context,
                                                        const opentlv_tag_t *tag,
                                                        opentlv_size_t value,
                                                        const opentlv_kind_t *kind,
                                                        opentlv_measurement_t *measurement);
typedef opentlv_result_t (*opentlv_format_emit_fn_t)(
    const void *context, const opentlv_tag_t *tag, const opentlv_kind_t *kind,
    const opentlv_measurement_t *measurement, uint8_t *prefix, size_t prefix_size, uint8_t *trailer,
    size_t trailer_size, size_t *prefix_written, size_t *trailer_written);

/** Immutable operations. validate is optional. Every other pointer corresponds
 * exactly to its capability. Measure validates all fallible emission inputs.
 * After successful preflight emit must succeed and write exactly both spans.
 * A misbehaving emitter's writes cannot be rolled back. All callbacks must
 * respect buffer bounds, retain no call-local pointers and contain exceptions.
 */
typedef struct opentlv_format_ops {
    opentlv_format_validate_fn_t validate;
    opentlv_format_decode_fn_t decode;
    opentlv_format_classify_fn_t classify;
    opentlv_format_measure_fn_t measure;
    opentlv_format_emit_fn_t emit;
} opentlv_format_ops_t;

/** Cursor-owned progress for a partially available header. */
typedef struct opentlv_header {
    size_t scanned, tag_size, length_size;
    opentlv_size_t count;
    opentlv_kind_t kind;
    opentlv_form_t form;
} opentlv_header_t;

typedef struct opentlv_read_limits {
    size_t max_tag_octets;
    opentlv_size_t max_value_octets;
    size_t max_depth;
} opentlv_read_limits_t;

typedef struct opentlv_stream_ops {
    opentlv_result_t (*header)(const opentlv_read_limits_t *, const uint8_t *, size_t,
                               opentlv_header_t *, opentlv_format_diagnostic_t *);
    opentlv_result_t (*trailer)(const uint8_t *, size_t, size_t *, opentlv_format_diagnostic_t *);
    opentlv_format_measure_fn_t measure_indefinite;
    void (*write_prefix)(const opentlv_tag_t *, const opentlv_measurement_t *, uint8_t *);
    void (*write_trailer)(uint8_t *);
} opentlv_stream_ops_t;

typedef struct opentlv_scan {
    opentlv_read_frame_t *frames;
    size_t capacity, depth, pos;
    opentlv_header_t header;
} opentlv_scan_t;

/** Initialize before use and treat members as read-only. Copies share the
 * custom table and context. Keep both alive and immutable at stable addresses
 * through the last use of any copy. Built-in settings are owned by value.
 */
typedef struct opentlv_format {
    const opentlv_format_ops_t *ops;
    const void *context;
    unsigned capabilities;
    opentlv_fixed_format_t fixed;
    const opentlv_stream_ops_t *stream;
    opentlv_read_limits_t limits;
} opentlv_format_t;

OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t
opentlv_format_init(opentlv_format_t *format, unsigned capabilities,
                    const opentlv_format_ops_t *ops, const void *context);
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t
opentlv_format_init_fixed(opentlv_format_t *format, const opentlv_fixed_format_t *settings);

/** Decode one complete encoding. END preserves decoded at an empty boundary.
 * Only success publishes decoded. The optional diagnostic is set on every call.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t
opentlv_format_decode(const opentlv_format_t *format, const uint8_t *input, size_t size,
                      opentlv_decoded_t *decoded, opentlv_format_diagnostic_t *diagnostic);

/** One-shot decode with exclusive frames for open indefinite containers. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_decode_with_workspace(
    const opentlv_format_t *format, const uint8_t *input, size_t size, opentlv_read_frame_t *frames,
    size_t capacity, opentlv_decoded_t *item, opentlv_format_diagnostic_t *diag);

/** Advance a streaming format by one structural event. Initialize scan to zero
 * and bind its exclusive frames and capacity. Keep its other members read-only.
 * Retry with the same format, classifier, input base and immutable prefix.
 * On failure only partial-header scratch changes.
 * opaque_definite skips definite container bodies as a single ELEMENT. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_scan_event(
    const opentlv_format_t *format, const uint8_t *input, size_t size, opentlv_scan_t *scan,
    const opentlv_classifier_t *classifier, int opaque_definite, opentlv_event_t *event,
    opentlv_decoded_t *item, opentlv_format_diagnostic_t *diag);

/** Classify a bare identifier. Only success publishes kind. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_classify(
    const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_kind_t *kind);

/** An optional kind must agree with intrinsic classification. Only success publishes sizes. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_measure(
    const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_size_t value,
    const opentlv_kind_t *kind, opentlv_measurement_t *measurement);

/** A null form selects definite. Logical measurement needs no payload storage. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_measure_form(
    const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_size_t value,
    const opentlv_kind_t *kind, const opentlv_form_t *form, opentlv_measurement_t *measurement);

/** Validate encoded constructed children before publishing the total. Scratch
 * holds one frame per nested child container. Only scratch may change on error. */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_measure_checked(
    const opentlv_format_t *format, const opentlv_element_t *element, const opentlv_kind_t *kind,
    const opentlv_form_t *form, opentlv_read_frame_t *scratch, size_t capacity,
    opentlv_size_t *total, opentlv_format_diagnostic_t *diag);

OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_encode_form(
    const opentlv_format_t *format, const opentlv_element_t *element, const opentlv_kind_t *kind,
    const opentlv_form_t *form, opentlv_read_frame_t *scratch, size_t scratch_capacity,
    uint8_t *output, size_t capacity, size_t *written, opentlv_format_diagnostic_t *diag);

/** Measure, emit framing and copy the payload once. Source, destination,
 * outputs and context must be disjoint. Short output publishes the required
 * native size. Other failures preserve written. See the emitter contract above.
 */
OPENTLV_NODISCARD OPENTLV_CORE_API opentlv_result_t opentlv_format_encode(
    const opentlv_format_t *format, const opentlv_element_t *element, const opentlv_kind_t *kind,
    uint8_t *output, size_t capacity, size_t *written, opentlv_format_diagnostic_t *diagnostic);

#ifdef __cplusplus
}
#endif

#endif /* OPENTLV_CORE_FORMAT_H */
