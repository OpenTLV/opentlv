// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#include "opentlv/core/structure.h"

/* Not an opentlv_kind_t enumerator, so a callback that stores nothing is detected. */
#define UNCLASSIFIED ((opentlv_kind_t)2)

opentlv_result_t opentlv_classifier_classify(const opentlv_classifier_t *classifier,
                                             const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    if (!classifier || !classifier->classify || !tag || !kind || (!tag->data && tag->size != 0)) {
        return OPENTLV_ERR_NULL_ARG;
    }
    opentlv_kind_t candidate = UNCLASSIFIED;
    const opentlv_result_t result = classifier->classify(classifier->context, tag, &candidate);
    if (result == OPENTLV_END) {
        /* OPENTLV_END is reserved for the end of a reader's input. */
        return OPENTLV_ERR_INVALID_ARG;
    }
    if (result != OPENTLV_OK) {
        return result;
    }
    if (candidate != OPENTLV_KIND_PRIMITIVE && candidate != OPENTLV_KIND_CONSTRUCTED) {
        return OPENTLV_ERR_INVALID_ARG;
    }
    *kind = candidate;
    return OPENTLV_OK;
}
