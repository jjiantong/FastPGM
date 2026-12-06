#ifndef FASTPGM_PCSTABLE_BATCH_H
#define FASTPGM_PCSTABLE_BATCH_H

#include <cstddef>
#include <cstdint>
#include <limits>

namespace fastpgm {
namespace detail {

// Used for both the flattened length and the offset of a set in the batch.
constexpr std::uintmax_t FlattenedConditioningElements(int sets, int depth) noexcept {
    static_assert(std::numeric_limits<std::uintmax_t>::digits >= 2 * std::numeric_limits<int>::digits,
                  "The product of two nonnegative ints must fit in uintmax_t.");
    return static_cast<std::uintmax_t>(sets) * depth;
}

constexpr bool FitsFlattenedConditioningBatch(std::uintmax_t elements, std::size_t vector_max_size) noexcept {
    // Counts3DGroup computes flattened endpoints such as (j + 1) * c_depth in int.
    return elements <= std::numeric_limits<int>::max() && elements <= vector_max_size;
}

} // namespace detail
} // namespace fastpgm

#endif // FASTPGM_PCSTABLE_BATCH_H
