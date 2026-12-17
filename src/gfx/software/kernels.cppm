module;

#if defined(_MSC_VER) && defined(AQR_HAVE_AVX2)
#include <intrin.h>
#endif

module aqr.gfx:software_kernels;

import std;
import aqr.core;
import :device;

namespace aqr::detail {

using composite_span = void (*)(std::uint8_t*, const float*, std::size_t, bool);
void composite_scalar(std::uint8_t* destination, const float* source, std::size_t count, bool bgra);

composite_span software_compositor();

namespace {
std::atomic<bool> force_scalar{false};
}
void use_scalar_kernels(bool enabled) { force_scalar.store(enabled); }

void composite_scalar(std::uint8_t* destination, const float* source, std::size_t count, bool bgra) {
    for (std::size_t pixel = 0; pixel < count; ++pixel) {
        const float inverse = 1 - source[3];

        for (std::size_t channel = 0; channel < 4; ++channel) {
            const auto component = bgra && channel < 3 ? 2 - channel : channel;
            const float value = source[component] * 255 + destination[channel] * inverse;
            destination[channel] = static_cast<std::uint8_t>(std::clamp(std::floor(value + 0.5f), 0.0f, 255.0f));
        }

        destination += 4;
        source += 4;
    }
}

#if defined(AQR_HAVE_AVX2)
void composite_avx2(std::uint8_t* destination, const float* source, std::size_t count, bool bgra);

bool software_avx2_available() {
#ifdef _MSC_VER
    int registers[4];
    __cpuid(registers, 1);

    if ((registers[2] & (1 << 27)) == 0 || (registers[2] & (1 << 28)) == 0 || (_xgetbv(0) & 6) != 6) {
        return false;
    }

    __cpuidex(registers, 7, 0);
    return (registers[1] & (1 << 5)) != 0;
#elif defined(__GNUC__) || defined(__clang__)
    return __builtin_cpu_supports("avx2");
#else
    return false;
#endif
}
#endif

composite_span software_compositor() {
    if (force_scalar.load()) {
        return composite_scalar;
    }

#if defined(AQR_HAVE_AVX2)
    if (software_avx2_available()) {
        return composite_avx2;
    }
#endif

    return composite_scalar;
}

void compose_with_kernels(std::span<std::uint8_t> destination, std::span<const float> source, bool bgra, bool scalar) {
    require(source.size() % 4 == 0 && destination.size() >= source.size(), "A composition span needs four components per pixel.");
    const auto compose = scalar ? composite_scalar : software_compositor();
    compose(destination.data(), source.data(), source.size() / 4, bgra);
}

}
