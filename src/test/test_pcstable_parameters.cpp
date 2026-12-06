#include <stdexcept>
#include <string>

#include "fastpgm/Parameter.h"
#include "fastpgm/fastpgm_api/fastpgm_api.h"
#include "fastpgm/structure_learning/PCStable.h"
#include "gtest/gtest.h"

namespace {

template <class Call>
void ExpectInvalidArgument(Call call, const std::string& message) {
    try {
        call();
        ADD_FAILURE() << "Expected std::invalid_argument";
    } catch (const std::invalid_argument& error) {
        EXPECT_EQ(message, error.what());
    }
}

TEST(PCStableParameterExceptions, DirectEntryPointsCanBeCaught) {
    auto* network = new Network(true);
    PCStable learning(network, 0.05);
    for (int value : {0, -2}) {
        const auto group_error = "PC-stable: group_size must be a positive integer (got " +
                                 std::to_string(value) + ").";
        const auto thread_error = "PC-stable: num_threads must be a positive integer (got " +
                                  std::to_string(value) + ").";
        ExpectInvalidArgument([&] {
            learning.StructLearnCompData(nullptr, value, 1, false, false, false, "", 0);
        }, group_error);
        ExpectInvalidArgument([&] {
            learning.StructLearnCompData(nullptr, 1, value, false, false, false, "", 0);
        }, thread_error);
        ExpectInvalidArgument([&] {
            learning.StructLearnByPCStable(nullptr, 1, value, false, nullptr, 0);
        }, group_error);
        ExpectInvalidArgument([&] {
            learning.StructLearnByPCStable(nullptr, value, 1, false, nullptr, 0);
        }, thread_error);
    }
    EXPECT_EQ(0, network->num_nodes);
    EXPECT_TRUE(network->vec_edges.empty());
    EXPECT_EQ(0, learning.num_ci_test);
}

TEST(PCStableParameterExceptions, LowLevelEntryPointsCheckBeforeChangingSearchState) {
    ChoiceGenerator generator(1, 1);
    const auto initial_choice = generator.choice;
    auto* network = new Network({new Node(0), new Node(1), new Node(2)}, "parameter test");
    PCStable learning(network, 0.05);
    network->AddUndirectedEdge(0, 1);
    network->AddUndirectedEdge(0, 2);
    network->num_edges = 2;
    network->vec_edges[0].process = NODE1;
    network->vec_edges[0].cg = &generator;
    network->vec_edges[0].vec_adj = {2};
    std::map<int, std::map<int, double>> adjacencies{{0, {{1, 1.0}, {2, 1.0}}}, {1, {{0, 1.0}}}, {2, {{0, 1.0}}}};
    const auto initial_adjacencies = adjacencies;
    learning.num_ci_test = 17;

    for (int value : {0, -2}) {
        SCOPED_TRACE(value);
        const auto suffix = " must be a positive integer (got " + std::to_string(value) + ").";
        const auto group_error = "PC-stable: group_size" + suffix;
        const auto thread_error = "PC-stable: num_threads" + suffix;
        const auto depth_error = "PC-stable: c_depth" + suffix;
        ExpectInvalidArgument([&] { learning.SearchAtDepth(nullptr, 1, 1, adjacencies, nullptr, value, 0); }, group_error);
        ExpectInvalidArgument([&] { learning.SearchAtDepth(nullptr, 1, value, adjacencies, nullptr, 1, 0); }, thread_error);
        ExpectInvalidArgument([&] { learning.SearchAtDepth(nullptr, value, 1, adjacencies, nullptr, 1, 0); }, depth_error);
        ExpectInvalidArgument([&] { learning.CheckEdge(nullptr, adjacencies, 1, 1, nullptr, value, 0); }, group_error);
        ExpectInvalidArgument([&] { learning.CheckEdge(nullptr, adjacencies, value, 1, nullptr, 1, 0); }, depth_error);
        ExpectInvalidArgument([&] { learning.Testing(nullptr, 1, 0, 0, 1, nullptr, value, 0); }, group_error);
        ExpectInvalidArgument([&] { learning.Testing(nullptr, value, 0, 0, 1, nullptr, 1, 0); }, depth_error);
    }

    EXPECT_EQ(17u, learning.num_ci_test);
    EXPECT_TRUE(learning.sepset.empty());
    EXPECT_EQ(initial_adjacencies, adjacencies);
    EXPECT_EQ(2, network->num_edges);
    ASSERT_EQ(2u, network->vec_edges.size());
    const auto& pending = network->vec_edges[0];
    EXPECT_EQ(NODE1, pending.process);
    EXPECT_EQ(&generator, pending.cg);
    EXPECT_EQ(initial_choice, generator.choice);
    EXPECT_EQ(std::vector<int>{2}, pending.vec_adj);
    EXPECT_FALSE(pending.finish);
    EXPECT_FALSE(pending.need_remove);
    const auto& fresh = network->vec_edges[1];
    EXPECT_EQ(NO, fresh.process);
    EXPECT_EQ(nullptr, fresh.cg);
    EXPECT_TRUE(fresh.vec_adj.empty());
    EXPECT_FALSE(fresh.finish);
    EXPECT_FALSE(fresh.need_remove);
}

TEST(PCStableParameterExceptions, PublicWrappersCheckBeforeLoadingData) {
    const std::string missing = "does-not-exist-pcstable-validation.csv";
    for (int value : {0, -2}) {
        for (bool invalid_group : {false, true}) {
            const int group = invalid_group ? value : 1;
            const int threads = invalid_group ? 1 : value;
            const std::string name = invalid_group ? "group_size" : "num_threads";
            const auto message = "PC-stable: " + name + " must be a positive integer (got " +
                                 std::to_string(value) + ").";
            ExpectInvalidArgument([&] { BNSL_PCStable(0, threads, group, 0.05, "", missing, false); },
                                  message);
            ExpectInvalidArgument([&] { BNL_PCStable(0, threads, group, 0.05, "", missing, false, false); },
                                  message);
            ExpectInvalidArgument([&] {
                C_PCStable_JT(0, threads, group, 0.05, "", missing, missing, false, false);
            }, message);
        }
    }
}

TEST(PCStableParameterExceptions, CLIParserCanBeCaughtByCppCallers) {
    Parameter params;
    char program[] = "fastpgm";
    char group[] = "-g";
    char threads[] = "-t";
    char fractional[] = "2.5";
    char overflow[] = "2147483648";
    char valid_group[] = "9";
    char valid_threads[] = "2";

    char* group_args[] = {program, group, fractional, nullptr};
    ExpectInvalidArgument([&] { params.ParseParameters(3, group_args); },
                          "Invalid group_size (-g): expected an integer representable as int (got 2.5).");
    char* missing_args[] = {program, threads, nullptr};
    ExpectInvalidArgument([&] { params.ParseParameters(2, missing_args); },
                          "Invalid num_threads (-t): expected an integer representable as int (got no value).");
    char* overflow_args[] = {program, threads, overflow, nullptr};
    ExpectInvalidArgument([&] { params.ParseParameters(3, overflow_args); },
                          "Invalid num_threads (-t): expected an integer representable as int (got 2147483648).");

    char* valid_args[] = {program, group, valid_group, threads, valid_threads, nullptr};
    params.ParseParameters(5, valid_args);
    EXPECT_EQ(9, params.group_size);
    EXPECT_EQ(2, params.num_threads);
}

} // namespace
