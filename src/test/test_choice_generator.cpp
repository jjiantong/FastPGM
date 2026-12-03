#include <stdexcept>
#include <vector>

#include "fastpgm/ChoiceGenerator.h"
#include "gtest/gtest.h"

namespace {

using Combination = std::vector<int>;
using Batch = std::vector<Combination>;

TEST(ChoiceGeneratorContract, EnumeratesCombinationsInOrder) {
    ChoiceGenerator pairs(4, 2);
    const Batch expected{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
    for (const auto& pair : expected) {
        EXPECT_EQ(pair, pairs.Next());
    }
    EXPECT_TRUE(pairs.Next().empty());
    EXPECT_TRUE(pairs.Next().empty());

    ChoiceGenerator singletons(4, 1);
    EXPECT_EQ((Batch{{0}, {1}, {2}, {3}, {}}), singletons.NextN(5));
    ChoiceGenerator all(4, 4);
    EXPECT_EQ((Combination{0, 1, 2, 3}), all.Next());
    EXPECT_TRUE(all.Next().empty());
}

TEST(ChoiceGeneratorContract, BatchesResumeAndPadTheTail) {
    ChoiceGenerator pairs(4, 2);
    EXPECT_TRUE(pairs.NextN(0).empty());
    EXPECT_EQ((Batch{{0, 1}, {0, 2}}), pairs.NextN(2));
    EXPECT_TRUE(pairs.NextN(0).empty());
    EXPECT_EQ((Combination{0, 3}), pairs.Next());
    EXPECT_EQ((Batch{{1, 2}, {1, 3}, {2, 3}, {}}), pairs.NextN(4));
    EXPECT_EQ((Batch{{}, {}}), pairs.NextN(2));
    EXPECT_TRUE(pairs.NextN(0).empty());
    EXPECT_TRUE(pairs.Next().empty());
}

TEST(ChoiceGeneratorContract, RejectsInvalidParametersWithoutAdvancing) {
    EXPECT_THROW(ChoiceGenerator(0, 0), std::invalid_argument);
    EXPECT_THROW(ChoiceGenerator(3, 0), std::invalid_argument);
    EXPECT_THROW(ChoiceGenerator(3, -1), std::invalid_argument);
    EXPECT_THROW(ChoiceGenerator(-1, 1), std::invalid_argument);
    EXPECT_THROW(ChoiceGenerator(2, 3), std::invalid_argument);

    ChoiceGenerator singles(3, 1);
    EXPECT_EQ((Combination{0}), singles.Next());
    EXPECT_THROW(singles.NextN(-1), std::invalid_argument);
    EXPECT_EQ((Batch{{1}, {2}, {}}), singles.NextN(3));
    EXPECT_TRUE(singles.Next().empty());
}

} // namespace
