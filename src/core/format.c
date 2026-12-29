// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/format.h"
#include "internal/fixed.h"
#include "opentlv/core/detail/framing.h"
#include "internal/validation.h"
#include <string.h>

OPENTLV_NODISCARD static opentlv_result_t fixed_decode(const void *context, const uint8_t *input,
                                                       size_t size, opentlv_framing_t *framing,
                                                       opentlv_format_diagnostic_t *diag)
{
    const opentlv_fixed_format_t *fixed = context;
    const size_t tag = fixed->identifier.size;
    const size_t length = fixed->length.size;
    const size_t prefix = tag + length; /* Checked at construction. */
    opentlv_diagnostic_field_t field = OPENTLV_DIAGNOSTIC_FIELD_TAG;
    size_t offset = 0;
    opentlv_size_t required = tag;
    if (size >= prefix) {
        const opentlv_size_t value = opentlv_fixed_length_decode(fixed->length, input + tag);
        if (value <= size - prefix) {
            const size_t end = prefix + (size_t)value;
            *framing = (opentlv_framing_t){
                end, prefix, end, 0, tag, tag, length, 0, OPENTLV_KIND_PRIMITIVE};
            return OPENTLV_OK;
        }
        field = OPENTLV_DIAGNOSTIC_FIELD_VALUE;
        offset = prefix;
        required = value;
    } else if (size >= tag) {
        field = OPENTLV_DIAGNOSTIC_FIELD_LENGTH;
        offset = tag;
        required = length;
    }
    if (diag) {
        *diag = (opentlv_format_diagnostic_t){
            OPENTLV_ERR_TRUNCATED, field, 1, 1, 1, offset, required, size - offset};
    }
    return OPENTLV_ERR_TRUNCATED;
}

/* Only publish a measurement whose complete encoding fits the logical size domain. */
OPENTLV_NODISCARD static opentlv_result_t
publish_measurement(const opentlv_measurement_t *candidate, opentlv_measurement_t *out)
{
    if (candidate->prefix > OPENTLV_SIZE_MAX - candidate->value ||
        candidate->trailer > OPENTLV_SIZE_MAX - candidate->value - candidate->prefix) {
        return OPENTLV_ERR_OVERFLOW;
    }
    *out = *candidate;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static opentlv_result_t
fixed_measure(const void *context, const opentlv_tag_t *tag, opentlv_size_t value,
              const opentlv_kind_t *kind, opentlv_measurement_t *measurement)
{
    const opentlv_fixed_format_t *fixed = context;
    (void)kind;
    if (fixed->identifier.size != tag->size) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    if (!opentlv_fixed_length_fits(fixed->length.size, value)) {
        return OPENTLV_ERR_INVALID_LENGTH;
    }
    const opentlv_measurement_t sizes = {tag->size + fixed->length.size, value, 0};
    return publish_measurement(&sizes, measurement);
}

OPENTLV_NODISCARD static opentlv_result_t
fixed_emit(const void *context, const opentlv_tag_t *tag, const opentlv_kind_t *kind,
           const opentlv_measurement_t *measurement, uint8_t *prefix, size_t prefix_size,
           uint8_t *trailer, size_t trailer_size, size_t *prefix_written, size_t *trailer_written)
{
    const opentlv_fixed_format_t *fixed = context;
    (void)kind;
    (void)trailer;
    (void)trailer_size;
    memcpy(prefix, tag->data, tag->size);
    opentlv_fixed_length_encode(fixed->length, measurement->value, prefix + tag->size);
    *prefix_written = prefix_size;
    *trailer_written = 0;
    return OPENTLV_OK;
}

static const opentlv_format_ops_t fixed_ops = {NULL, fixed_decode, NULL, fixed_measure, fixed_emit};

OPENTLV_NODISCARD static int has(unsigned flags, unsigned required)
{
    return (flags & required) == required;
}

/* Validate operation groups once. Initialized descriptors and borrowed tables are immutable. */
OPENTLV_NODISCARD static int valid_groups(unsigned flags, const opentlv_format_ops_t *ops)
{
    const unsigned decode = OPENTLV_FORMAT_CAPABILITY_DECODE;
    const unsigned classify = OPENTLV_FORMAT_CAPABILITY_CLASSIFY;
    const unsigned measure = OPENTLV_FORMAT_CAPABILITY_MEASURE;
    const unsigned emit = OPENTLV_FORMAT_CAPABILITY_EMIT;
    const unsigned read = OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ;
    const unsigned begin = OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN;
    const unsigned preserve = OPENTLV_FORMAT_CAPABILITY_SIZE_PRESERVING;
    const unsigned operations = (ops->decode ? decode : 0u) | (ops->classify ? classify : 0u) |
                                (ops->measure ? measure : 0u) | (ops->emit ? emit : 0u);
    const unsigned promises = read | begin | preserve;
    return operations && (flags & ~promises) == operations &&
           (!has(flags, emit) || has(flags, measure)) &&
           (!has(flags, read) || has(flags, decode)) && (!has(flags, begin) || has(flags, emit)) &&
           (!has(flags, preserve) || has(flags, decode | emit));
}

/* END and output/workspace capacity results belong to the outer operation. */
OPENTLV_NODISCARD static opentlv_result_t callback_status(opentlv_result_t code)
{
    switch (code) {
    case OPENTLV_OK:
    case OPENTLV_ERR_MALFORMED:
    case OPENTLV_ERR_INVALID_TAG_SIZE:
    case OPENTLV_ERR_INVALID_LENGTH:
    case OPENTLV_ERR_INVALID_ARG:
    case OPENTLV_ERR_NULL_ARG:
    case OPENTLV_ERR_LIMIT:
    case OPENTLV_ERR_OVERFLOW:
    case OPENTLV_ERR_NATIVE_SIZE:
        return code;
    default:
        return OPENTLV_ERR_CALLBACK;
    }
}

opentlv_result_t opentlv_format_init(opentlv_format_t *format, unsigned capabilities,
                                     const opentlv_format_ops_t *ops, const void *context)
{
    if (!format || !ops) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (ops == &fixed_ops || !valid_groups(capabilities, ops)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (ops->validate) {
        const opentlv_result_t code = callback_status(ops->validate(context));
        if (code != OPENTLV_OK) {
            return code;
        }
    }
    const opentlv_format_t initial = {
        ops, context, capabilities, {{0}, {0, OPENTLV_BYTE_ORDER_BIG_ENDIAN}}, NULL, {0, 0, 0}};
    *format = initial;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_format_init_fixed(opentlv_format_t *format,
                                           const opentlv_fixed_format_t *settings)
{
    if (!format) {
        return OPENTLV_ERR_NULL_ARG;
    }
    size_t header;
    const opentlv_result_t code = opentlv_fixed_format_header_size(settings, &header);
    if (code == OPENTLV_OK) {
        const unsigned flags =
            OPENTLV_FORMAT_CAPABILITY_DECODE | OPENTLV_FORMAT_CAPABILITY_MEASURE |
            OPENTLV_FORMAT_CAPABILITY_EMIT | OPENTLV_FORMAT_CAPABILITY_STRUCTURAL_READ |
            OPENTLV_FORMAT_CAPABILITY_MEASURED_BEGIN | OPENTLV_FORMAT_CAPABILITY_UNMEASURED_BEGIN |
            OPENTLV_FORMAT_CAPABILITY_SIZE_PRESERVING;
        *format = (opentlv_format_t){&fixed_ops, NULL, flags, *settings, NULL, {0, 0, 0}};
    }
    return code;
}

OPENTLV_NODISCARD static opentlv_result_t require(const opentlv_format_t *format, unsigned flag)
{
    if (!format) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!format->ops) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    return has(format->capabilities, flag) ? OPENTLV_OK : OPENTLV_ERR_UNSUPPORTED;
}

OPENTLV_NODISCARD static int valid_kind(opentlv_kind_t kind)
{
    return kind == OPENTLV_KIND_PRIMITIVE || kind == OPENTLV_KIND_CONSTRUCTED;
}

/* The built-in Fixed fast paths pass their settings directly. */
static const void *custom_context(const opentlv_format_t *format)
{
    return format->stream ? (const void *)&format->limits : format->context;
}

/* The caller has checked the capability and the identifier view. */
OPENTLV_NODISCARD static opentlv_result_t
classify_checked(const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    opentlv_kind_t candidate = (opentlv_kind_t)2;
    const opentlv_result_t code =
        callback_status(format->ops->classify(custom_context(format), tag, &candidate));
    if (code != OPENTLV_OK) {
        return code;
    }
    if (!valid_kind(candidate)) {
        return OPENTLV_ERR_CALLBACK;
    }
    *kind = candidate;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_format_classify(const opentlv_format_t *format, const opentlv_tag_t *tag,
                                         opentlv_kind_t *kind)
{
    if (!tag || !kind || (!tag->data && tag->size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_result_t code = require(format, OPENTLV_FORMAT_CAPABILITY_CLASSIFY);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (!tag->size) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    return classify_checked(format, tag, kind);
}

OPENTLV_NODISCARD static int within(size_t start, size_t size, size_t limit)
{
    return start <= limit && size <= limit - start;
}

OPENTLV_NODISCARD static int valid_framing(const opentlv_framing_t *f, size_t size, int classified)
{
    if (!f->extent || f->extent > size || f->value_end > f->extent ||
        f->value_begin > f->value_end || !f->tag_size ||
        !within(f->tag_offset, f->tag_size, f->value_begin) || f->has_kind != classified ||
        (classified && !valid_kind(f->kind))) {
        return 0;
    }
    if (!f->length_size) {
        return !f->length_offset;
    }
    return within(f->length_offset, f->length_size, f->value_begin) &&
           (f->length_offset + f->length_size <= f->tag_offset ||
            f->tag_offset + f->tag_size <= f->length_offset);
}

OPENTLV_NODISCARD static int valid_diagnostic(const opentlv_format_diagnostic_t *d, size_t size)
{
    /* Each presence flag must be either zero or one. */
    const unsigned present =
        (unsigned)d->has_offset | (unsigned)d->has_required | (unsigned)d->has_available;
    return present <= 1 && (unsigned)d->field <= OPENTLV_DIAGNOSTIC_FIELD_TRAILER &&
           (d->field != OPENTLV_DIAGNOSTIC_FIELD_NONE || !present) && d->offset <= size &&
           (d->has_offset || !d->offset) && d->available <= size - d->offset &&
           (d->has_available || !d->available) && (d->has_required || !d->required);
}

OPENTLV_NODISCARD static opentlv_result_t decode_custom(const opentlv_format_t *format,
                                                        const uint8_t *input, size_t size,
                                                        opentlv_framing_t *out,
                                                        opentlv_format_diagnostic_t *diag)
{
    opentlv_framing_t framing = {0};
    framing.kind = (opentlv_kind_t)2;
    const opentlv_result_t code =
        format->ops->decode(custom_context(format), input, size, &framing, diag);
    if (diag && !valid_diagnostic(diag, size)) {
        return OPENTLV_ERR_CALLBACK;
    }
    if (code != OPENTLV_OK) {
        return code == OPENTLV_ERR_TRUNCATED ? code : callback_status(code);
    }
    const int classified = format->ops->classify != NULL;
    if (!valid_framing(&framing, size, classified)) {
        return OPENTLV_ERR_CALLBACK;
    }
    if (classified) {
        const opentlv_tag_t tag = {input + framing.tag_offset, framing.tag_size};
        opentlv_kind_t kind;
        if (classify_checked(format, &tag, &kind) != OPENTLV_OK || framing.kind != kind) {
            return OPENTLV_ERR_CALLBACK;
        }
    } else {
        framing.kind = OPENTLV_KIND_PRIMITIVE; /* No observation. */
    }
    *out = framing;
    return OPENTLV_OK;
}

OPENTLV_NODISCARD static opentlv_result_t decode_one(const opentlv_format_t *format,
                                                     const uint8_t *input, size_t size,
                                                     opentlv_decoded_t *decoded,
                                                     opentlv_format_diagnostic_t *diag)
{
    if (!decoded || (!input && size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_result_t code = require(format, OPENTLV_FORMAT_CAPABILITY_DECODE);
    if (code != OPENTLV_OK || !size) {
        return code == OPENTLV_OK ? OPENTLV_END : code;
    }
    if (format->stream) {
        return opentlv_format_decode_with_workspace(format, input, size, NULL, 0, decoded, diag);
    }
    opentlv_framing_t *framing = &decoded->framing;
    code = format->ops == &fixed_ops ? fixed_decode(&format->fixed, input, size, framing, diag)
                                     : decode_custom(format, input, size, framing, diag);
    if (code != OPENTLV_OK) {
        return code;
    }
    decoded->element = (opentlv_element_t){
        {input + framing->tag_offset, framing->tag_size},
        {input + framing->value_begin, framing->value_end - framing->value_begin}};
    decoded->form = OPENTLV_FORM_DEFINITE;
    decoded->length = (opentlv_length_t){
        framing->length_size ? input + framing->length_offset : NULL, framing->length_size};
    return OPENTLV_OK;
}

opentlv_result_t opentlv_format_decode(const opentlv_format_t *format, const uint8_t *input,
                                       size_t size, opentlv_decoded_t *decoded,
                                       opentlv_format_diagnostic_t *diagnostic)
{
    opentlv_format_diagnostic_t local = {0};
    const opentlv_result_t code =
        decode_one(format, input, size, decoded, diagnostic ? &local : NULL);
    if (diagnostic) {
        if (code == OPENTLV_ERR_CALLBACK || code == OPENTLV_OK) {
            local = (opentlv_format_diagnostic_t){0};
        }
        local.result = code;
        *diagnostic = local;
    }
    return code;
}

OPENTLV_NODISCARD static opentlv_result_t
measure_custom(const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_size_t value,
               const opentlv_kind_t *kind, opentlv_measurement_t *measurement)
{
    if (format->ops->classify) {
        opentlv_kind_t intrinsic;
        const opentlv_result_t code = classify_checked(format, tag, &intrinsic);
        if (code != OPENTLV_OK) {
            return code;
        }
        if (kind && intrinsic != *kind) {
            return OPENTLV_ERR_INVALID_ARG;
        }
    }
    opentlv_measurement_t candidate = {0, ~value, 0};
    const opentlv_result_t code =
        format->ops->measure(custom_context(format), tag, value, kind, &candidate);
    if (code != OPENTLV_OK) {
        return callback_status(code);
    }
    if (candidate.value != value || candidate.prefix < tag->size) {
        return OPENTLV_ERR_CALLBACK;
    }
    return publish_measurement(&candidate, measurement);
}

/* Both callers have checked the identifier view and the required operation. */
OPENTLV_NODISCARD static inline opentlv_result_t
measure_checked(const opentlv_format_t *format, const opentlv_tag_t *tag, opentlv_size_t value,
                const opentlv_kind_t *kind, opentlv_measurement_t *measurement)
{
    if (kind && !valid_kind(*kind)) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (format->ops == &fixed_ops) {
        return fixed_measure(&format->fixed, tag, value, kind, measurement);
    }
    return measure_custom(format, tag, value, kind, measurement);
}

opentlv_result_t opentlv_format_measure(const opentlv_format_t *format, const opentlv_tag_t *tag,
                                        opentlv_size_t value, const opentlv_kind_t *kind,
                                        opentlv_measurement_t *measurement)
{
    if (!tag || !measurement || (!tag->data && tag->size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_result_t code = require(format, OPENTLV_FORMAT_CAPABILITY_MEASURE);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (!tag->size) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    return measure_checked(format, tag, value, kind, measurement);
}

/* Emit only into the two framing spans. Payload copying follows successful emission. */
OPENTLV_NODISCARD static opentlv_result_t
emit_checked(const opentlv_format_t *format, const opentlv_tag_t *tag, const opentlv_kind_t *kind,
             const opentlv_measurement_t *sizes, uint8_t *output, size_t total)
{
    const size_t prefix = (size_t)sizes->prefix;
    const size_t trailer = (size_t)sizes->trailer;
    uint8_t *tail = output + (total - trailer);
    size_t prefix_written = ~prefix, trailer_written = ~trailer;
    if (format->ops == &fixed_ops) {
        return fixed_emit(&format->fixed, tag, kind, sizes, output, prefix, tail, trailer,
                          &prefix_written, &trailer_written);
    }
    const opentlv_result_t code =
        format->ops->emit(custom_context(format), tag, kind, sizes, output, prefix, tail, trailer,
                          &prefix_written, &trailer_written);
    if (OPENTLV_DETAIL_EMIT_FAILED(code, prefix_written, prefix, trailer_written, trailer)) {
        return OPENTLV_ERR_CALLBACK;
    }
    return OPENTLV_OK;
}

/* A structural read-back is unnecessary to choose the outer role: the raw tag
 * supplies it. Keep the classification for the subsequent child preflight. */
static opentlv_result_t measure_stream(const opentlv_format_t *format, const opentlv_tag_t *tag,
                                       opentlv_size_t value, const opentlv_kind_t *kind,
                                       opentlv_form_t form, opentlv_kind_t *role,
                                       opentlv_measurement_t *measurement)
{
    if (form != OPENTLV_FORM_DEFINITE && form != OPENTLV_FORM_INDEFINITE) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    opentlv_result_t code = opentlv_format_classify(format, tag, role);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (kind && *kind != *role) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    const opentlv_format_measure_fn_t measure =
        form == OPENTLV_FORM_INDEFINITE ? format->stream->measure_indefinite : format->ops->measure;
    return measure(&format->limits, tag, value, role, measurement);
}

opentlv_result_t opentlv_format_measure_form(const opentlv_format_t *format,
                                             const opentlv_tag_t *tag, opentlv_size_t value,
                                             const opentlv_kind_t *kind, const opentlv_form_t *form,
                                             opentlv_measurement_t *measurement)
{
    if (!form || *form == OPENTLV_FORM_DEFINITE) {
        return opentlv_format_measure(format, tag, value, kind, measurement);
    }
    if (!measurement || !format || !tag || (!tag->data && tag->size)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (*form != OPENTLV_FORM_INDEFINITE) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (!format->stream) {
        return OPENTLV_ERR_UNSUPPORTED;
    }
    opentlv_kind_t role;
    return measure_stream(format, tag, value, kind, *form, &role, measurement);
}

static opentlv_result_t preflight(const opentlv_format_t *format, const opentlv_element_t *element,
                                  const opentlv_kind_t *kind, const opentlv_form_t *form,
                                  opentlv_read_frame_t *scratch, size_t capacity,
                                  opentlv_measurement_t *sizes, opentlv_format_diagnostic_t *diag)
{
    if (!element || (!scratch && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    const opentlv_tag_t *tag = &element->tag;
    if (!tag->data && tag->size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!tag->size || (format->ops == &fixed_ops && tag->size != format->fixed.identifier.size)) {
        return OPENTLV_ERR_INVALID_TAG_SIZE;
    }
    if (!element->value.data && element->value.size) {
        return OPENTLV_ERR_NULL_ARG;
    }
    if (!format->stream) {
#if SIZE_MAX < OPENTLV_SIZE_MAX
        if (element->value.size > SIZE_MAX) {
            return OPENTLV_ERR_NATIVE_SIZE;
        }
#endif
        return opentlv_format_measure_form(format, tag, element->value.size, kind, form, sizes);
    }
    opentlv_kind_t role;
    opentlv_result_t code = measure_stream(format, tag, element->value.size, kind,
                                           form ? *form : OPENTLV_FORM_DEFINITE, &role, sizes);
    if (code != OPENTLV_OK) {
        return code;
    }
#if SIZE_MAX < OPENTLV_SIZE_MAX
    if (element->value.size > SIZE_MAX) {
        return OPENTLV_ERR_NATIVE_SIZE;
    }
#endif
    if (role != OPENTLV_KIND_CONSTRUCTED) {
        return OPENTLV_OK;
    }
    if (!format->limits.max_depth) {
        return OPENTLV_ERR_DEPTH;
    }
    const size_t levels = format->limits.max_depth - 1;
    opentlv_scan_t scan = {scratch, capacity < levels ? capacity : levels, 0, 0, {0}};
    const size_t length = (size_t)element->value.size;
    while (scan.pos < length || scan.depth) {
        opentlv_event_t event;
        opentlv_decoded_t child;
        code = opentlv_format_scan_event(format, element->value.data, length, &scan, NULL, 0,
                                         &event, &child, diag);
        if (code != OPENTLV_OK) {
            return code;
        }
    }
    return OPENTLV_OK;
}

opentlv_result_t
opentlv_format_measure_checked(const opentlv_format_t *format, const opentlv_element_t *element,
                               const opentlv_kind_t *kind, const opentlv_form_t *form,
                               opentlv_read_frame_t *scratch, size_t capacity,
                               opentlv_size_t *total, opentlv_format_diagnostic_t *diag)
{
    opentlv_format_diagnostic_t details = {0};
    opentlv_measurement_t sizes = {0};
    opentlv_result_t code =
        total ? require(format, OPENTLV_FORMAT_CAPABILITY_MEASURE) : OPENTLV_ERR_NULL_ARG;
    if (code == OPENTLV_OK) {
        code = preflight(format, element, kind, form, scratch, capacity, &sizes, &details);
    }
    if (code == OPENTLV_OK) {
        *total = sizes.prefix + sizes.value + sizes.trailer;
    }
    if (diag) {
        details.result = code;
        *diag = details;
    }
    return code;
}

OPENTLV_NODISCARD static opentlv_result_t
encode_one(const opentlv_format_t *format, const opentlv_element_t *element,
           const opentlv_kind_t *kind, const opentlv_form_t *form, opentlv_read_frame_t *scratch,
           size_t scratch_capacity, uint8_t *output, size_t capacity, size_t *written,
           opentlv_format_diagnostic_t *diag)
{
    if (!element || !written || (!output && capacity)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_result_t code = require(format, OPENTLV_FORMAT_CAPABILITY_EMIT);
    if (code != OPENTLV_OK) {
        return code;
    }
    const opentlv_tag_t *tag = &element->tag;
    opentlv_measurement_t sizes;
    code = preflight(format, element, kind, form, scratch, scratch_capacity, &sizes, diag);
    if (code != OPENTLV_OK) {
        return code;
    }
    const opentlv_size_t logical = sizes.prefix + sizes.value + sizes.trailer;
#if SIZE_MAX < OPENTLV_SIZE_MAX
    if (logical > SIZE_MAX) {
        /* Fixed reports native overflow for a representable value plus its header. */
        return format->ops == &fixed_ops ? OPENTLV_ERR_OVERFLOW : OPENTLV_ERR_NATIVE_SIZE;
    }
#endif
    const size_t total = (size_t)logical;
    if (!output || total > capacity) {
        *written = total;
        return OPENTLV_ERR_BUFFER_TOO_SHORT;
    }
    code = emit_checked(format, tag, kind, &sizes, output, total);
    if (code != OPENTLV_OK) {
        return code;
    }
    if (sizes.value) {
        memcpy(output + (size_t)sizes.prefix, element->value.data, (size_t)sizes.value);
    }
    *written = total;
    return OPENTLV_OK;
}

opentlv_result_t opentlv_format_encode_form(const opentlv_format_t *format,
                                            const opentlv_element_t *element,
                                            const opentlv_kind_t *kind, const opentlv_form_t *form,
                                            opentlv_read_frame_t *scratch, size_t scratch_capacity,
                                            uint8_t *output, size_t capacity, size_t *written,
                                            opentlv_format_diagnostic_t *diagnostic)
{
    opentlv_format_diagnostic_t details = {0};
    const opentlv_result_t code = encode_one(format, element, kind, form, scratch, scratch_capacity,
                                             output, capacity, written, &details);
    if (diagnostic) {
        details.result = code;
        if (code == OPENTLV_ERR_BUFFER_TOO_SHORT) {
            details.field = OPENTLV_DIAGNOSTIC_FIELD_ELEMENT;
            details.has_offset = 1;
            details.has_required = 1;
            details.has_available = 1;
            details.required = *written;
            details.available = capacity;
        }
        *diagnostic = details;
    }
    return code;
}

opentlv_result_t opentlv_format_encode(const opentlv_format_t *format,
                                       const opentlv_element_t *element, const opentlv_kind_t *kind,
                                       uint8_t *output, size_t capacity, size_t *written,
                                       opentlv_format_diagnostic_t *diag)
{
    return opentlv_format_encode_form(format, element, kind, NULL, NULL, 0, output, capacity,
                                      written, diag);
}
