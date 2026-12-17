module;

#include <immintrin.h>

module aqr.gfx;

import std;
import :software_kernels;

namespace aqr::detail {

void composite_avx2(std::uint8_t* destination, const float* source, std::size_t count, bool bgra) {
    while (count >= 2) {
        auto shown = _mm256_loadu_ps(source);

        if (bgra) {
            shown = _mm256_permute_ps(shown, _MM_SHUFFLE(3, 0, 1, 2));
        }

        const auto alpha = _mm256_permute_ps(shown, _MM_SHUFFLE(3, 3, 3, 3));
        const auto bytes = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(destination));
        const auto previous = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(bytes));
        auto result = _mm256_add_ps(_mm256_mul_ps(shown, _mm256_set1_ps(255)), _mm256_mul_ps(previous, _mm256_sub_ps(_mm256_set1_ps(1), alpha)));
        result = _mm256_min_ps(_mm256_set1_ps(255), _mm256_max_ps(_mm256_setzero_ps(), _mm256_floor_ps(_mm256_add_ps(result, _mm256_set1_ps(0.5f)))));
        const auto words = _mm256_cvttps_epi32(result);
        const auto packed16 = _mm_packus_epi32(_mm256_castsi256_si128(words), _mm256_extracti128_si256(words, 1));
        const auto packed8 = _mm_packus_epi16(packed16, packed16);
        _mm_storel_epi64(reinterpret_cast<__m128i*>(destination), packed8);
        source += 8;
        destination += 8;
        count -= 2;
    }
    composite_scalar(destination, source, count, bgra);
}

}
