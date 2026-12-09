#ifndef OPENTLV_TEST_INTEGRATION_GENERATOR_HPP
#define OPENTLV_TEST_INTEGRATION_GENERATOR_HPP

#include <cstddef>
#include <cstdint>

namespace integration_test {

// splitmix64, so every standard library generates the same sequences.
class generator {
public:
    explicit generator(uint64_t seed) : state_(seed) {}

    uint64_t next()
    {
        uint64_t z = (state_ += 0x9E3779B97F4A7C15U);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9U;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBU;
        return z ^ (z >> 31);
    }

    size_t below(size_t bound) { return bound == 0 ? 0 : static_cast<size_t>(next() % bound); }
    bool chance(size_t percent) { return below(100) < percent; }

private:
    uint64_t state_;
};

} // namespace integration_test

#endif // OPENTLV_TEST_INTEGRATION_GENERATOR_HPP
