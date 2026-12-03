#include <array>
#include <cmath>
#include <utility>
#include <vector>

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

} // namespace
