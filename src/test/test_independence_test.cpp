#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "../fastpgm/structure_learning/CellTableDimensions.h"
#include "gtest/gtest.h"
#include "fastpgm/structure_learning/IndependenceTest.h"

namespace {

constexpr int kX = 0;
constexpr int kY = 1;
constexpr int kStratum = 2;
constexpr int kReplica = 3;
constexpr int kXCopy = 4;
constexpr int kConstant = 5;
constexpr double kAlpha = 0.05;

using Rows = std::vector<std::vector<int>>;

class FrequencyDataset : public Dataset {
public:
    FrequencyDataset(std::vector<int> cardinalities, const Rows& rows) {
        num_vars = static_cast<int>(cardinalities.size());
        num_instance = static_cast<int>(rows.size());
        num_of_possible_values_of_disc_vars = std::move(cardinalities);
        dataset_columns = new int*[num_vars]();
        for (int column = 0; column < num_vars; ++column) {
            dataset_columns[column] = new int[num_instance];
            for (int sample = 0; sample < num_instance; ++sample) {
                dataset_columns[column][sample] = rows[sample][column];
            }
        }
    }
};

void AppendTable(Rows& rows, const std::array<int, 4>& counts,
                 const std::vector<int>& conditioning_values) {
    for (int cell = 0; cell < 4; ++cell) {
        std::vector<int> row{cell / 2, cell % 2};
        row.insert(row.end(), conditioning_values.begin(), conditioning_values.end());
        rows.insert(rows.end(), counts[cell], row);
    }
}

Rows ReferenceRows() {
    Rows rows;
    for (int replica = 0; replica < 2; ++replica) {
        // X and Y are independent within each stratum, but associated after pooling.
        AppendTable(rows, {16, 4, 4, 1}, {0, replica});
        AppendTable(rows, {1, 4, 4, 16}, {1, replica});
    }
    for (auto& row : rows) {
        row.push_back(row[kX]);
        row.push_back(0);
    }
    return rows;
}

void ExpectGroupResult(const IndependenceTest::Result& result, int first) {
    const bool independent = first >= 0;
    EXPECT_EQ(independent, result.is_independent);
    EXPECT_EQ(first, result.first);
    EXPECT_DOUBLE_EQ(independent ? -1.0 : 0.0, result.p_value);
}

TEST(IndependenceTestRegression, PositiveDegreesOfFreedomMatchesAnalyticalTables) {
    Timer timer;
    Rows independent_rows;
    AppendTable(independent_rows, {8, 8, 8, 8}, {});
    FrequencyDataset independent_data({2, 2}, independent_rows);
    IndependenceTest independent_test(&independent_data, kAlpha);
    const auto marginal_independence = independent_test.ComputeGSquareXY(kX, kY, &timer);
    EXPECT_TRUE(marginal_independence.is_independent);
    EXPECT_DOUBLE_EQ(1.0, marginal_independence.p_value);

    FrequencyDataset dataset({2, 2, 2, 2, 2, 1}, ReferenceRows());
    IndependenceTest test(&dataset, kAlpha);
    // The pooled table is {34, 16, 16, 34}. Each expected cell is 25.
    const double pooled_g2 = 4 * (34 * std::log(34.0 / 25) + 16 * std::log(16.0 / 25));
    const auto marginal_dependence = test.ComputeGSquareXY(kX, kY, &timer);
    EXPECT_FALSE(marginal_dependence.is_independent);
    EXPECT_NEAR(std::erfc(std::sqrt(pooled_g2 / 2)), marginal_dependence.p_value, 1e-12);

    const auto given_stratum = test.ComputeGSquareXYZ(kX, kY, {kStratum}, &timer);
    EXPECT_TRUE(given_stratum.is_independent);
    EXPECT_DOUBLE_EQ(1.0, given_stratum.p_value);

    // Conditioning on replica splits the same G² across two one-degree-of-freedom tables.
    const auto given_replica = test.ComputeGSquareXYZ(kX, kY, {kReplica}, &timer);
    EXPECT_FALSE(given_replica.is_independent);
    EXPECT_NEAR(std::exp(-pooled_g2 / 2), given_replica.p_value, 1e-12);

    const auto given_replica_and_constant = test.ComputeGSquareXYZ(kX, kY, {kReplica, kConstant}, &timer);
    EXPECT_FALSE(given_replica_and_constant.is_independent);
    EXPECT_NEAR(given_replica.p_value, given_replica_and_constant.p_value, 1e-12);

    ExpectGroupResult(test.IndependenceResult(kX, kY, {kReplica, kStratum}, "g square", &timer, 2), 1);
    ExpectGroupResult(test.IndependenceResult(kX, kY, {kStratum, kReplica}, "g square", &timer, 2), 0);
}

TEST(IndependenceTestRegression, ZeroDegreesOfFreedomMatchesSingleItemBehavior) {
    FrequencyDataset dataset({2, 2, 2, 2, 2, 1}, ReferenceRows());
    Timer timer;
    for (double alpha : {kAlpha, 1.0}) {
        SCOPED_TRACE(alpha);
        IndependenceTest test(&dataset, alpha);

        const auto marginal = test.ComputeGSquareXY(kConstant, kY, &timer);
        EXPECT_TRUE(marginal.is_independent);
        EXPECT_DOUBLE_EQ(1.0, marginal.p_value);
        EXPECT_EQ(-1, marginal.first);

        // Conditioning on the copy of X makes X constant in each observed stratum.
        const auto conditional = test.ComputeGSquareXYZ(kX, kY, {kXCopy}, &timer);
        EXPECT_TRUE(conditional.is_independent);
        EXPECT_DOUBLE_EQ(1.0, conditional.p_value);
        EXPECT_EQ(0, conditional.first);

        const auto conditional_pair = test.ComputeGSquareXYZ(kX, kY, {kXCopy, kReplica}, &timer);
        EXPECT_TRUE(conditional_pair.is_independent);
        EXPECT_DOUBLE_EQ(1.0, conditional_pair.p_value);

        const auto positive_df = test.ComputeGSquareXYZ(kX, kY, {kStratum}, &timer);
        EXPECT_DOUBLE_EQ(1.0, positive_df.p_value);
        EXPECT_EQ(alpha < 1.0, positive_df.is_independent);

        ExpectGroupResult(test.ComputeGSquareXYZGroup(kX, kY, {kReplica, kXCopy}, 2, &timer), 1);
        ExpectGroupResult(test.ComputeGSquareXYZGroup(kX, kY, {kXCopy, kStratum}, 2, &timer), 0);
        ExpectGroupResult(test.ComputeGSquareXYZGroup(kX, kY, {kStratum, kXCopy, kReplica}, 3, &timer),
                          alpha < 1.0 ? 0 : 1);
        ExpectGroupResult(test.ComputeGSquareXYZGroup(kX, kY, {kStratum, kReplica, kXCopy, kReplica}, 2, &timer),
                          alpha < 1.0 ? 0 : 1);
    }
}

TEST(IndependenceTestRegression, WideBatchesReturnTheFirstIndependentIndex) {
    Rows rows = ReferenceRows();
    std::vector<int> cardinalities{2, 2, 2, 2, 2, 1};
    std::vector<int> conditioning_sets{kReplica};
    // Replicas of the dependent conditioning variable give eight distinct candidates.
    for (int i = 0; i < 7; ++i) {
        conditioning_sets.push_back(static_cast<int>(cardinalities.size()));
        cardinalities.push_back(2);
        for (auto& row : rows) {
            const int replica = row[kReplica];
            row.push_back(replica);
        }
    }
    FrequencyDataset dataset(std::move(cardinalities), rows);
    Timer timer;
    IndependenceTest test(&dataset, kAlpha);

    conditioning_sets.push_back(kXCopy);
    ExpectGroupResult(test.IndependenceResult(kX, kY, conditioning_sets, "g square", &timer, 9), 8);
    std::swap(conditioning_sets[2], conditioning_sets.back());
    ExpectGroupResult(test.IndependenceResult(kX, kY, conditioning_sets, "g square", &timer, 9), 2);
    conditioning_sets[2] = kConstant;
    ExpectGroupResult(test.IndependenceResult(kX, kY, conditioning_sets, "g square", &timer, 9), -1);
}

TEST(CellTableDimensions, ChecksArithmeticBeforeAllocation) {
    using namespace fastpgm::detail;
    const int limit = std::numeric_limits<int>::max();
    EXPECT_EQ(limit - 1, CheckedCellTableProduct(limit / 2, 2));
    EXPECT_EQ(limit, CheckedCellTableProduct(limit, 1));
    EXPECT_THROW(CheckedCellTableProduct(limit / 2 + 1, 2), CellTableSizeError);
    EXPECT_THROW(CheckedCellTableProduct(1, 0), CellTableSizeError);
    EXPECT_EQ(limit, CheckedCellTableSum(limit - 1, 1));
    EXPECT_THROW(CheckedCellTableSum(limit - 1, 2), CellTableSizeError);

    const std::size_t array_limit = std::numeric_limits<std::size_t>::max() / sizeof(int);
    EXPECT_EQ(array_limit, CheckedIntArrayElements(array_limit));
    EXPECT_THROW(CheckedIntArrayElements(static_cast<std::uintmax_t>(array_limit) + 1), CellTableSizeError);
    EXPECT_EQ(2u, CheckedIntArrayElements(2, 2 * sizeof(int)));
    EXPECT_THROW(CheckedIntArrayElements(2, 2 * sizeof(int) - 1), CellTableSizeError);
}

TEST(CellTableDimensions, RejectsUnrepresentableTablesBeforeAllocatingCounts) {
    using namespace fastpgm::detail;
    const int limit = std::numeric_limits<int>::max();
    const int large = limit / 2 + 1;
    EXPECT_THROW(Counts2D(large, 2, 0, 1), CellTableSizeError);
    EXPECT_THROW(Counts3D(1, 1, 0, 1, {large, 2}, {2, 3}), CellTableSizeError);
    EXPECT_THROW(Counts3D(1, 1, 0, 1, {1, large, 2}, {2, 3, 4}), CellTableSizeError);
    EXPECT_THROW(Counts3D(1, 2, 0, 1, {large}, {2}), CellTableSizeError);
    EXPECT_THROW(Counts3DGroup(1, 1, 0, 1, {large, 2, 1, 1}, {2, 3, 2, 3}, 2), CellTableSizeError);
    EXPECT_THROW(Counts3DGroup(1, 1, 0, 1, {large, large}, {2, 3}, 2), CellTableSizeError);

    // Each table fits on its own, but two of them exceed the int index range.
    const int configurations = limit / 4 + 1;
    EXPECT_EQ(large, CheckedMarginalTableElements(2, configurations));
    EXPECT_THROW(Counts3DGroup(2, 1, 0, 1, {configurations, configurations}, {2, 3}, 2), CellTableSizeError);
}

TEST(CellTableDimensions, RejectsInvalidDirectGroupedShapeBeforeReadingData) {
    IndependenceTest test(nullptr, kAlpha);
    Timer timer;
    for (int invalid_count : {0, -2}) {
        EXPECT_THROW(test.ComputeGSquareXYZGroup(kX, kY, {2}, invalid_count, &timer), std::invalid_argument);
    }
    EXPECT_THROW(test.ComputeGSquareXYZGroup(kX, kY, {}, 1, &timer), std::invalid_argument);
    EXPECT_THROW(test.ComputeGSquareXYZGroup(kX, kY, {2}, 2, &timer), std::invalid_argument);
    EXPECT_THROW(test.ComputeGSquareXYZGroup(kX, kY, {2, 3, 4}, 2, &timer), std::invalid_argument);
}

TEST(CellTableDimensions, DepthTwoGroupedCountsMatchSingleTablesAndPermutations) {
    Rows rows;
    const int weights_x[2][2] = {{4, 1}, {1, 4}};
    const int weights_y[2][3] = {{4, 1, 1}, {1, 2, 3}};
    for (int stratum : {0, 1}) {
        for (int replica : {0, 1}) {
            for (int category : {0, 1, 2}) {
                for (int x : {0, 1}) {
                    for (int y : {0, 1, 2}) {
                        rows.insert(rows.end(), weights_x[stratum][x] * weights_y[stratum][y],
                                    {x, y, stratum, replica, category, 0});
                    }
                }
            }
        }
    }
    FrequencyDataset data({2, 3, 2, 2, 3, 1}, rows);
    Timer timer;
    const std::vector<int> sets{3, 5, 2, 4};
    const std::vector<int> reversed_sets{5, 3, 4, 2};
    Counts3DGroup grouped(2, 3, kX, kY, {2, 1, 2, 3}, sets, 2);
    grouped.FillTableGroup(&data, 2, &timer);
    Counts3DGroup reversed(3, 2, kY, kX, {1, 2, 3, 2}, reversed_sets, 2);
    reversed.FillTableGroup(&data, 2, &timer);
    EXPECT_EQ((std::vector<int>{2, 6}), grouped.dimz);
    EXPECT_EQ(2, grouped.cum_dims[1]);

    for (int m : {0, 1}) {
        SCOPED_TRACE(m);
        const int first = grouped.cond_dims[2 * m];
        const int second = grouped.cond_dims[2 * m + 1];
        Counts3D single(2, 3, kX, kY, {first, second}, {sets[2 * m], sets[2 * m + 1]});
        single.FillTable(&data, &timer);
        ASSERT_EQ(grouped.dimz[m], single.dimz);
        EXPECT_EQ(second, single.cum_levels[0]);
        for (int z = 0; z < single.dimz; ++z) {
            const int g = grouped.cum_dims[m] + z;
            const int r = reversed.cum_dims[m] + (z % second) * first + z / second;
            EXPECT_EQ(single.nk[z], grouped.nk[g]);
            EXPECT_EQ(single.nk[z], reversed.nk[r]);
            for (int y = 0; y < 3; ++y) {
                EXPECT_EQ(single.nj[3 * z + y], grouped.nj[3 * g + y]);
                EXPECT_EQ(single.nj[3 * z + y], reversed.ni[3 * r + y]);
            }
            for (int x = 0; x < 2; ++x) {
                EXPECT_EQ(single.ni[2 * z + x], grouped.ni[2 * g + x]);
                EXPECT_EQ(single.ni[2 * z + x], reversed.nj[2 * r + x]);
                for (int y = 0; y < 3; ++y) {
                    const int count = single.n[6 * z + 3 * x + y];
                    EXPECT_EQ(count, grouped.n[6 * g + 3 * x + y]);
                    EXPECT_EQ(count, reversed.n[6 * r + 2 * y + x]);
                    if (m == 1) {
                        EXPECT_EQ(2 * weights_x[z / 3][x] * weights_y[z / 3][y], count);
                    }
                }
            }
        }
    }

    IndependenceTest test(&data, kAlpha);
    EXPECT_FALSE(test.ComputeGSquareXYZ(kX, kY, {3, 5}, &timer).is_independent);
    EXPECT_TRUE(test.ComputeGSquareXYZ(kX, kY, {2, 4}, &timer).is_independent);
    ExpectGroupResult(test.ComputeGSquareXYZGroup(kX, kY, sets, 2, &timer), 1);
    ExpectGroupResult(test.ComputeGSquareXYZGroup(kY, kX, reversed_sets, 2, &timer), 1);
}

} // namespace
