#ifndef FASTPGM_CELL_TABLE_DIMENSIONS_H
#define FASTPGM_CELL_TABLE_DIMENSIONS_H

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace fastpgm {
namespace detail {

class CellTableSizeError : public std::length_error {
public:
    using std::length_error::length_error;
};

inline int CheckedCardinality(int cardinality) {
    if (cardinality <= 0) {
        throw CellTableSizeError("Contingency table requires positive category counts.");
    }
    return cardinality;
}

inline int CheckedCellTableProduct(int left, int right) {
    if (CheckedCardinality(right) > std::numeric_limits<int>::max() / CheckedCardinality(left)) {
        throw CellTableSizeError("Contingency table dimension product exceeds the int index range.");
    }
    return left * right;
}

// The running total is nonnegative and each table contributes at least one configuration.
inline int CheckedCellTableSum(int total, int configurations) {
    if (CheckedCardinality(configurations) > std::numeric_limits<int>::max() - total) {
        throw CellTableSizeError("Total number of contingency table configurations exceeds the int index range.");
    }
    return total + configurations;
}

inline std::size_t CheckedIntArrayElements(std::uintmax_t elements,
                                          std::size_t byte_limit = std::numeric_limits<std::size_t>::max()) {
    if (elements > byte_limit / sizeof(int)) {
        throw CellTableSizeError("Contingency table array size in bytes exceeds the supported range.");
    }
    return static_cast<std::size_t>(elements);
}

inline std::size_t CheckedMarginalTableElements(int dimx, int dimy) {
    return CheckedIntArrayElements(CheckedCellTableProduct(dimx, dimy));
}

inline int CheckedConditioningDepth(std::size_t elements, int group_size) {
    if (group_size <= 0 || elements == 0 || elements % group_size != 0) {
        throw std::invalid_argument("Conditional G-square requires a positive group size and a nonempty flattened "
                                    "conditioning vector with the same positive depth for every set.");
    }
    if (elements > std::numeric_limits<int>::max()) {
        throw CellTableSizeError("Flattened conditioning size exceeds the contingency table int index range.");
    }
    return static_cast<int>(elements / group_size);
}

} // namespace detail
} // namespace fastpgm

#endif // FASTPGM_CELL_TABLE_DIMENSIONS_H
