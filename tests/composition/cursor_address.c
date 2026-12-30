// SPDX-License-Identifier: MIT

#include <opentlv/io/format_io.h>

typedef opentlv_result_t (*reader_next_fn)(opentlv_format_reader_t *, opentlv_decoded_t *,
                                           opentlv_format_diagnostic_t *);

reader_next_fn c_reader_next(void)
{
    return &opentlv_format_reader_next;
}
