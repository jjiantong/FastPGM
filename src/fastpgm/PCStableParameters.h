#ifndef FASTPGM_PCSTABLE_PARAMETERS_H
#define FASTPGM_PCSTABLE_PARAMETERS_H

#include <stdexcept>
#include <string>

namespace fastpgm {
namespace detail {

// The CLI handles these options without intercepting unrelated argument errors.
class PCStableParameterError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

inline void ValidatePCStableGroupSize(int group_size) {
    if (group_size <= 0) {
        throw PCStableParameterError("PC-stable: group_size must be a positive integer (got " +
                                     std::to_string(group_size) + ").");
    }
}

inline void ValidatePCStableParameters(int group_size, int num_threads) {
    ValidatePCStableGroupSize(group_size);
    if (num_threads <= 0) {
        throw PCStableParameterError("PC-stable: num_threads must be a positive integer (got " +
                                     std::to_string(num_threads) + ").");
    }
}

inline void ValidatePCStableDepth(int c_depth) {
    if (c_depth <= 0) {
        throw PCStableParameterError("PC-stable: c_depth must be a positive integer (got " +
                                     std::to_string(c_depth) + ").");
    }
}

} // namespace detail
} // namespace fastpgm

#endif // FASTPGM_PCSTABLE_PARAMETERS_H
