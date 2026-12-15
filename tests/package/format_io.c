#include <opentlv/io/format_io.h>
#include <string.h>

static opentlv_result_t classify(void *unused, const opentlv_tag_t *tag, opentlv_kind_t *kind)
{
    (void)unused;
    *kind = tag->data[0] == 0x20 ? OPENTLV_KIND_CONSTRUCTED : OPENTLV_KIND_PRIMITIVE;
    return OPENTLV_OK;
}

int main(void)
{
    const uint8_t input[] = {0x20, 2, 1, 0};
    uint8_t output[sizeof input];
    const opentlv_fixed_format_t fixed = {{1}, {1, OPENTLV_BYTE_ORDER_BIG_ENDIAN}};
    const opentlv_classifier_t policy = {classify, NULL};
    opentlv_format_t format;
    opentlv_format_tree_reader_t reader;
    opentlv_format_tree_writer_t writer;
    opentlv_read_frame_t read_frame;
    opentlv_write_frame_t write_frame;
    opentlv_event_t event;
    if (opentlv_format_init_fixed(&format, &fixed) != OPENTLV_OK ||
        opentlv_format_tree_reader_init(&reader, input, sizeof input, &format, &policy, &read_frame,
                                        1) != OPENTLV_OK ||
        opentlv_format_tree_writer_init(&writer, output, sizeof output, &format, &policy,
                                        &write_frame, 1) != OPENTLV_OK)
        return 1;
    opentlv_result_t code;
    while ((code = opentlv_format_tree_reader_next(&reader, &event, NULL)) == OPENTLV_OK) {
        const opentlv_size_t *budget =
            event.kind == OPENTLV_EVENT_KIND_BEGIN ? &event.element.value.size : NULL;
        if (opentlv_format_tree_writer_write(&writer, &event, budget, NULL) != OPENTLV_OK)
            return 1;
    }
    if (code != OPENTLV_END || opentlv_format_tree_writer_finish(&writer) != OPENTLV_OK ||
        writer.output.pos != sizeof input || memcmp(output, input, sizeof input))
        return 1;
    opentlv_format_reader_t flat;
    opentlv_format_writer_t sink;
    opentlv_decoded_t item;
    return opentlv_format_reader_init(&flat, input, sizeof input, &format) != OPENTLV_OK ||
           opentlv_format_writer_init(&sink, output, sizeof output, &format) != OPENTLV_OK ||
           opentlv_format_reader_next(&flat, &item, NULL) != OPENTLV_OK ||
           opentlv_format_writer_write(&sink, &item.element, NULL) != OPENTLV_OK ||
           sink.pos != sizeof output || memcmp(output, input, sizeof input);
}
