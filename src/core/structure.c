// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/structure.h"

/* Not a tlv_kind_t enumerator, so a callback that stores nothing is detected. */
#define UNCLASSIFIED ((tlv_kind_t)2)

tlv_result_t tlv_classify(const tlv_classifier_t *classifier, const tlv_tag_t *tag,
                          tlv_kind_t *kind)
{
    if (!classifier || !classifier->classify || !tag || !kind || (!tag->data && tag->size != 0)) {
        return TLV_ERR_NULL_ARG;
    }
    tlv_kind_t candidate = UNCLASSIFIED;
    const tlv_result_t result = classifier->classify(classifier->context, tag, &candidate);
    if (result == TLV_END) {
        /* TLV_END is reserved for the end of a reader's input. */
        return TLV_ERR_INVALID_ARG;
    }
    if (result != TLV_OK) {
        return result;
    }
    if (candidate != TLV_KIND_PRIMITIVE && candidate != TLV_KIND_CONSTRUCTED) {
        return TLV_ERR_INVALID_ARG;
    }
    *kind = candidate;
    return TLV_OK;
}
