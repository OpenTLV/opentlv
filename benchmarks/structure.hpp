// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Marek Cingel

#ifndef OPENTLV_BENCHMARK_STRUCTURE_HPP
#define OPENTLV_BENCHMARK_STRUCTURE_HPP

#include <opentlv/tlv.h>
#include <opentlv/tlv.hpp>

#include <string>
#include <vector>

// Structural workloads: whole-stream traversals and encodings of nested Fixed
// TLV, with flat equivalents for comparison. They are separate from the v1
// catalog in fixtures.hpp, so the flat performance protocol stays unchanged.
namespace opentlv_bench::tree {

enum class operation { flat_read, flat_write, tree_read, tree_write, tree_skip };

// flat: `count` primitive roots. wide: one container with `count` primitive
// children. chain: `count` nested containers around one primitive.
enum class shape { flat, wide, chain };

struct workload {
    operation op;
    shape form;
    size_t count;

    std::string id() const;
};

std::vector<workload> workloads();

// What a completed or failed run observed. Readers count published events or
// elements, writers count accepted ones.
struct observation {
    opentlv_result_t result = OPENTLV_ERR_INVALID_ARG;
    size_t events = SIZE_MAX;
    size_t position = SIZE_MAX;
    size_t depth = SIZE_MAX;
};

// One stream encoded byte by byte without OpenTLV, and the events that the
// Tree Reader must publish for it. Event views borrow the wire bytes.
class fixture {
public:
    explicit fixture(const workload &entry);
    fixture(const fixture &) = delete;
    fixture &operator=(const fixture &) = delete;

    const workload &entry() const { return entry_; }
    const opentlv_fixed_format_t &format() const { return format_; }
    const std::vector<uint8_t> &wire() const { return wire_; }
    const std::vector<opentlv_event_t> &events() const { return events_; }
    // Frames needed by the deepest element, which every structural cursor receives.
    size_t frames() const { return frames_; }
    // Events or elements that one operation publishes or accepts.
    size_t processed() const;

    // An empty string means the run, its published events and the output match.
    std::string validate(const observation &seen, const std::vector<opentlv_event_t> &published,
                         const std::vector<uint8_t> &output) const;

private:
    workload entry_;
    opentlv_fixed_format_t format_;
    std::vector<uint8_t> wire_;
    std::vector<opentlv_event_t> events_;
    size_t frames_ = 0;
};

// Optional limits for failure checks. Zero keeps the fixture's size.
struct limits {
    const uint8_t *input = nullptr;
    size_t input_size = 0;
    size_t frames = SIZE_MAX;
    size_t output_size = SIZE_MAX;
};

// Tags whose first byte has the high bit set are constructed.
opentlv_result_t classify(void *context, const opentlv_tag_t *tag, opentlv_kind_t *kind);

// The C99 calls for one prepared operation. reset() initializes the cursor
// outside the timed interval and run() performs the whole operation.
class c_runner {
public:
    c_runner(const fixture &data, uint8_t *output, const limits &bounds = {},
             opentlv_diagnostic_t *details = nullptr);
    c_runner(const c_runner &) = delete;
    c_runner &operator=(const c_runner &) = delete;

    opentlv_result_t reset();
    // Record each published event or element when `published` is not null.
    observation run(std::vector<opentlv_event_t> *published = nullptr);

private:
    const fixture &data_;
    const uint8_t *input_;
    size_t input_size_;
    uint8_t *output_;
    size_t output_size_;
    opentlv_diagnostic_t *details_;
    opentlv_classifier_t classifier_;
    std::vector<opentlv_frame_t> frames_;
    std::vector<opentlv_element_t> elements_;
    opentlv_reader_t reader_{};
    opentlv_writer_t writer_{};
    opentlv_tree_reader_t tree_reader_{};
    opentlv_tree_writer_t tree_writer_{};
};

class cpp_runner {
public:
    cpp_runner(const fixture &data, uint8_t *output, const limits &bounds = {},
               opentlv::diagnostic *details = nullptr);
    cpp_runner(const cpp_runner &) = delete;
    cpp_runner &operator=(const cpp_runner &) = delete;

    opentlv_result_t reset();
    observation run(std::vector<opentlv_event_t> *published = nullptr);

private:
    struct policy {
        opentlv::result operator()(opentlv::tag_view tag, opentlv::kind &role) const noexcept;
    };

    const fixture &data_;
    opentlv::fixed_format format_;
    opentlv::byte_view input_;
    opentlv::mutable_byte_view output_;
    opentlv::diagnostic *details_;
    policy policy_;
    opentlv::classifier classifier_{policy_};
    std::vector<opentlv::frame> frames_;
    std::vector<opentlv::element_view> elements_;
    std::vector<opentlv::event> events_;
    opentlv::reader reader_;
    opentlv::writer writer_;
    opentlv::tree_reader tree_reader_;
    opentlv::tree_writer tree_writer_;
};

} // namespace opentlv_bench::tree

#endif /* OPENTLV_BENCHMARK_STRUCTURE_HPP */
