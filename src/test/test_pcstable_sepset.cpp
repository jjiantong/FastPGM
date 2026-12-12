#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "../fastpgm/structure_learning/CellTableDimensions.h"
#include "../fastpgm/structure_learning/PCStableBatch.h"
#include "fastpgm/PotentialTableBase.h"
#include "fastpgm/structure_learning/PCStable.h"
#include "gtest/gtest.h"

namespace {

using Rows = std::vector<std::vector<int>>;
using NodePair = std::pair<int, int>;
using Adjacencies = std::map<int, std::map<int, double>>;
using SeparatingSets = std::map<NodePair, std::set<int>>;

class BinaryDataset : public Dataset {
public:
    explicit BinaryDataset(const Rows& rows) {
        num_vars = static_cast<int>(rows.front().size());
        num_instance = static_cast<int>(rows.size());
        num_of_possible_values_of_disc_vars.assign(num_vars, 2);
        vars_possible_values_ids.assign(num_vars, {{"0", 0}, {"1", 1}});
        dataset_columns = new int*[num_vars]();
        for (int col = 0; col < num_vars; ++col) {
            dataset_columns[col] = new int[num_instance];
            for (int row = 0; row < num_instance; ++row) {
                dataset_columns[col][row] = rows[row][col];
            }
        }
    }
};

Rows ChainRows(int columns, const std::vector<int>& separators) {
    // X and Y are associated marginally, and independent given the stratum.
    // Other columns carry a repeated binary value independent of (X, Y, stratum).
    const std::array<int, 4> counts[] = {{16, 4, 4, 1}, {1, 4, 4, 16}};
    Rows rows;
    for (int stratum : {0, 1}) {
        for (int repeat : {0, 1}) {
            for (int cell = 0; cell < 4; ++cell) {
                std::vector<int> row(columns, repeat);
                row[0] = cell / 2;
                row[1] = cell % 2;
                for (int col : separators) {
                    row[col] = stratum;
                }
                rows.insert(rows.end(), counts[stratum][cell], row);
            }
        }
    }
    return rows;
}

Rows TwoCauseRows() {
    // X and Y are independent given both causes, but not given one cause and a replica.
    Rows rows;
    for (int replica : {0, 1}) {
        for (int s : {0, 1}) {
            for (int t : {0, 1}) {
                const int weight[] = {2 - s - t, s + t};
                for (int x : {0, 1}) {
                    for (int y : {0, 1}) {
                        rows.insert(rows.end(), 32 * weight[x] * weight[y], {x, y, replica, s, t});
                    }
                }
            }
        }
    }
    return rows;
}

Adjacencies BuildSkeleton(Network& network, const std::vector<NodePair>& edges) {
    Adjacencies adjacencies;
    for (int node = 0; node < network.num_nodes; ++node) {
        adjacencies.emplace(node, std::map<int, double>{});
    }
    for (const auto& edge : edges) {
        network.AddUndirectedEdge(edge.first, edge.second);
        adjacencies.at(edge.first).emplace(edge.second, 1.0);
        adjacencies.at(edge.second).emplace(edge.first, 1.0);
    }
    network.num_edges = static_cast<int>(edges.size());
    return adjacencies;
}

void ExpectLayerSkeleton(Network& network, const Adjacencies& adjacencies, const std::set<NodePair>& expected) {
    EXPECT_EQ(expected.size(), network.vec_edges.size());
    EXPECT_EQ(expected.size(), static_cast<std::size_t>(network.num_edges));
    std::set<NodePair> stored;
    for (auto& edge : network.vec_edges) {
        const int left = edge.GetNode1()->GetNodeIndex();
        const int right = edge.GetNode2()->GetNodeIndex();
        EXPECT_TRUE(stored.emplace(left, right).second);
        EXPECT_EQ(nullptr, edge.cg);
        EXPECT_FALSE(edge.need_remove);
    }
    EXPECT_EQ(expected, stored);
    std::set<NodePair> adjacency_pairs;
    for (const auto& node : adjacencies) {
        for (const auto& neighbor : node.second) {
            EXPECT_EQ(1u, adjacencies.at(neighbor.first).count(node.first));
            adjacency_pairs.emplace(std::minmax(node.first, neighbor.first));
        }
    }
    EXPECT_EQ(expected, adjacency_pairs);
}

TEST(PCStableDagExtension, TwoNodeLearningProducesTheSameDirectionOnEveryRun) {
    Rows rows(16, {0, 0});
    rows.insert(rows.end(), 16, {1, 1});
    BinaryDataset data(rows);
    for (int run = 0; run < 2; ++run) {
        PCStable learner(new Network(true), 0.05);
        learner.StructLearnCompData(&data, 1, 1, true, false, false, "", 0);
        auto& graph = *learner.network;
        ASSERT_EQ(1u, graph.vec_edges.size());
        EXPECT_EQ(1, graph.num_edges);
        const auto& edge = graph.vec_edges.front();
        EXPECT_EQ(1, edge.node1->GetNodeIndex());
        EXPECT_EQ(0, edge.node2->GetNodeIndex());
        EXPECT_EQ(TAIL, edge.end_point1);
        EXPECT_EQ(ARROW, edge.end_point2);
        EXPECT_EQ(std::set<int>{1}, graph.GetParentIdxesOfNode(0));
        EXPECT_EQ(std::set<int>{0}, graph.GetChildrenIdxesOfNode(1));
        EXPECT_FALSE(graph.ContainCircle());
        EXPECT_EQ(1u, learner.num_ci_test);
    }
}

TEST(PCStableReuse, ReplacesRootNodesCachesAndTablesBeforeLearningFewerColumns) {
    BinaryDataset first(ChainRows(4, {2}));
    BinaryDataset second(ChainRows(3, {2}));
    first.vec_var_names = {"P", "Q", "R", "S"};
    second.vec_var_names = {"X", "Y", "Z"};
    auto* network = new Network(true);
    PCStable reused(network, 0.05);
    reused.StructLearnCompData(&first, 1, 1, true, true, false, "", 0);
    ASSERT_EQ(5, network->num_nodes);
    EXPECT_EQ("ROOT", network->FindNodePtrByIndex(4)->node_name);
    ASSERT_EQ(5u, network->GetTopoOrd().size());
    network->vec_default_elim_ord.assign(network->topo_ord.rbegin(), network->topo_ord.rend());
    for (int i = 0; i < network->num_nodes; ++i) {
        network->pts.emplace_back();
        auto* node = static_cast<DiscreteNode*>(network->FindNodePtrByIndex(i));
        network->pts.back().ConstructPotentialTableWithEmptyPotentials(node, network);
    }

    reused.StructLearnCompData(&second, 1, 1, true, false, false, "", 0);
    PCStable fresh(new Network(true), 0.05);
    fresh.StructLearnCompData(&second, 1, 1, true, false, false, "", 0);

    auto edge_directions = [](const Network& graph) {
        std::vector<std::tuple<int, EndPoint, int, EndPoint>> result;
        for (const auto& edge : graph.vec_edges) {
            result.emplace_back(edge.node1->GetNodeIndex(), edge.end_point1,
                                edge.node2->GetNodeIndex(), edge.end_point2);
        }
        return result;
    };
    EXPECT_EQ(network, reused.network);
    ASSERT_EQ(3, network->num_nodes);
    ASSERT_EQ(3u, network->map_idx_node_ptr.size());
    for (int i = 0; i < network->num_nodes; ++i) {
        EXPECT_EQ(second.vec_var_names[i], network->FindNodePtrByIndex(i)->node_name);
        EXPECT_EQ(fresh.network->GetParentIdxesOfNode(i), network->GetParentIdxesOfNode(i));
        EXPECT_EQ(fresh.network->GetChildrenIdxesOfNode(i), network->GetChildrenIdxesOfNode(i));
    }
    EXPECT_EQ(fresh.network->num_edges, network->num_edges);
    EXPECT_EQ(edge_directions(*fresh.network), edge_directions(*network));
    EXPECT_EQ(fresh.network->GetTopoOrd(), network->GetTopoOrd());
    EXPECT_EQ(fresh.num_ci_test, reused.num_ci_test);
    EXPECT_EQ(fresh.sepset, reused.sepset);
    EXPECT_FALSE(reused.sepset.empty());
    EXPECT_TRUE(network->pts.empty());
    EXPECT_TRUE(network->vec_default_elim_ord.empty());
}

TEST(PCStableReuse, DiscardsPendingChecksAndCanLearnAfterAnInputSizeError) {
    BinaryDataset data(ChainRows(4, {2}));
    BinaryDataset invalid(ChainRows(3, {2}));
    invalid.num_of_possible_values_of_disc_vars = {std::numeric_limits<int>::max(), 2, 2};
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    const auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {0, 3}, {1, 2}});
    Timer timer;
    ASSERT_TRUE(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0));
    ASSERT_NE(nullptr, learner.network->vec_edges.front().cg);

    EXPECT_THROW(learner.StructLearnCompData(&invalid, 1, 1, false, false, false, "", 0),
                 fastpgm::detail::CellTableSizeError);
    EXPECT_EQ(0u, learner.num_ci_test);
    EXPECT_TRUE(learner.network->vec_edges.empty());

    learner.StructLearnCompData(&data, 1, 1, false, false, false, "", 0);
    EXPECT_EQ(11u, learner.num_ci_test);
    EXPECT_EQ((SeparatingSets{{{0, 1}, {2}}, {{0, 3}, {}}, {{1, 3}, {}}, {{2, 3}, {}}}), learner.sepset);
    EXPECT_EQ(4u, learner.network->map_idx_node_ptr.size());
}

TEST(PCStableSeparatingSets, RecordsEmptyAndNonemptySetsAndClearsThemOnTheNextRun) {
    BinaryDataset first(ChainRows(4, {2}));
    BinaryDataset second(ChainRows(4, {3}));
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&first);
    Timer timer;

    learner.StructLearnByPCStable(&first, 1, 2, false, &timer, 0);
    const SeparatingSets first_expected{{{0, 1}, {2}}, {{0, 3}, {}}, {{1, 3}, {}}, {{2, 3}, {}}};
    EXPECT_EQ(first_expected, learner.sepset);
    EXPECT_EQ(11u, learner.num_ci_test);

    learner.StructLearnByPCStable(&second, 1, 2, false, &timer, 0);
    const SeparatingSets second_expected{{{0, 1}, {3}}, {{0, 2}, {}}, {{1, 2}, {}}, {{2, 3}, {}}};
    EXPECT_EQ(second_expected, learner.sepset);
    EXPECT_EQ(11u, learner.num_ci_test);
}

TEST(PCStableSeparatingSets, KeepsTheFirstHitAcrossBatchesAndEndpoints) {
    struct Scenario {
        const char* name;
        int group_size;
        std::vector<int> first_neighbors;
        std::vector<int> second_neighbors;
        std::vector<int> separators;
        int expected;
        std::vector<std::uint64_t> target_tests;
        std::uint64_t layer_tests;
    };
    const Scenario scenarios[] = {
        {"first batch with two hits", 3, {2, 3, 4}, {}, {3, 4}, 3, {3}, 12},
        {"later full batch", 2, {2, 3, 4, 5}, {}, {5}, 5, {2, 2}, 14},
        {"partial tail batch", 3, {2, 3, 4, 5, 6}, {}, {6}, 6, {3, 2}, 22},
        {"switch to second endpoint", 2, {2, 3}, {4, 5, 6}, {5}, 5, {2, 0, 2}, 15},
        {"both endpoints exhausted", 2, {2, 3}, {4, 5}, {6}, -1, {2, 0, 2, 0}, 12},
        {"insufficient candidates", 2, {}, {}, {6}, -1, {0}, 0},
    };
    for (const auto& scenario : scenarios) {
        SCOPED_TRACE(scenario.name);
        BinaryDataset data(ChainRows(7, scenario.separators));
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        std::vector<NodePair> edges{{0, 1}};
        for (int neighbor : scenario.first_neighbors) {
            edges.emplace_back(0, neighbor);
        }
        for (int neighbor : scenario.second_neighbors) {
            edges.emplace_back(1, neighbor);
        }
        auto adjacencies = BuildSkeleton(*learner.network, edges);
        Timer timer;
        for (std::size_t i = 0; i < scenario.target_tests.size(); ++i) {
            SCOPED_TRACE(i);
            const auto before = learner.num_ci_test;
            const bool requeue = learner.CheckEdge(&data, adjacencies, 1, 0, &timer, scenario.group_size, 0);
            EXPECT_EQ(scenario.target_tests[i], learner.num_ci_test - before);
            ASSERT_EQ(i + 1 < scenario.target_tests.size(), requeue);
        }
        EXPECT_EQ(nullptr, learner.network->vec_edges.front().cg);

        learner.network->vec_edges.clear();
        adjacencies = BuildSkeleton(*learner.network, edges);
        const auto before_layer = learner.num_ci_test;
        learner.SearchAtDepth(&data, 1, 1, adjacencies, &timer, scenario.group_size, 0);
        EXPECT_EQ(scenario.layer_tests, learner.num_ci_test - before_layer);

        const auto found = learner.sepset.find({0, 1});
        auto& network = *learner.network;
        const int edge_index = network.GetUndirectedEdge(network.FindNodePtrByIndex(0),
                                                         network.FindNodePtrByIndex(1));
        EXPECT_EQ(0u, learner.sepset.count({1, 0}));
        EXPECT_EQ(scenario.expected < 0, adjacencies.at(0).count(1) == 1);
        EXPECT_EQ(scenario.expected < 0, adjacencies.at(1).count(0) == 1);
        EXPECT_EQ(scenario.expected < 0, edge_index >= 0);
        if (scenario.expected >= 0) {
            ASSERT_NE(learner.sepset.end(), found);
            EXPECT_EQ(std::set<int>{scenario.expected}, found->second);
        } else {
            EXPECT_EQ(learner.sepset.end(), found);
            ASSERT_GE(edge_index, 0);
            const auto& edge = network.vec_edges[edge_index];
            EXPECT_FALSE(edge.need_remove);
            EXPECT_EQ(nullptr, edge.cg);
            EXPECT_EQ(scenario.second_neighbors, edge.vec_adj);
        }
    }
}

TEST(PCStableSeparatingSets, StoresTheWholeWinningSetOnTheEdgeBeforeRemoval) {
    BinaryDataset data(TwoCauseRows());
    for (bool include_replica : {false, true}) {
        SCOPED_TRACE(include_replica);
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        std::vector<NodePair> edges{{0, 1}, {0, 3}, {0, 4}};
        if (include_replica) {
            edges.emplace_back(0, 2);
        }
        auto adjacencies = BuildSkeleton(*learner.network, edges);
        Timer timer;

        // {3, 4} is the only set in the short batch or the third set in the full batch.
        EXPECT_FALSE(learner.CheckEdge(&data, adjacencies, 2, 0, &timer, 3, 0));
        const auto& edge = learner.network->vec_edges.front();
        EXPECT_TRUE(edge.need_remove);
        EXPECT_EQ(nullptr, edge.cg);
        EXPECT_EQ((std::vector<int>{3, 4}), edge.vec_adj);
        EXPECT_EQ(include_replica ? 3u : 1u, learner.num_ci_test);
        EXPECT_TRUE(learner.sepset.empty());
    }
}

TEST(PCStableConditioningBatch, LengthAndOffsetsFitTheirIndexTypes) {
    using fastpgm::detail::FitsFlattenedConditioningBatch;
    using fastpgm::detail::FlattenedConditioningElements;
    const int max_indices = std::numeric_limits<int>::max();
    const auto int_limit = static_cast<std::uintmax_t>(max_indices);
    const auto vector_limit = std::numeric_limits<std::size_t>::max();

    EXPECT_EQ(int_limit, FlattenedConditioningElements(max_indices, 1));
    EXPECT_TRUE(FitsFlattenedConditioningBatch(int_limit, vector_limit));
    EXPECT_EQ(int_limit - 1, FlattenedConditioningElements(max_indices - 1, 1));
    const int pairs = max_indices / 2;
    const auto length = FlattenedConditioningElements(pairs, 2);
    const auto last_offset = FlattenedConditioningElements(pairs - 1, 2);
    EXPECT_EQ(int_limit - 1, length);
    EXPECT_EQ(length, last_offset + 2);
    EXPECT_TRUE(FitsFlattenedConditioningBatch(length, vector_limit));
    const auto oversized = FlattenedConditioningElements(pairs + 1, 2);
    EXPECT_EQ(int_limit + 1, oversized);
    EXPECT_FALSE(FitsFlattenedConditioningBatch(oversized, vector_limit));
    EXPECT_TRUE(FitsFlattenedConditioningBatch(6, 6));
    EXPECT_FALSE(FitsFlattenedConditioningBatch(6, 5));
}

TEST(PCStableSeparatingSets, DistinguishesMissingAndRecordedEmptySetsDuringOrientation) {
    BinaryDataset data(ChainRows(3, {2}));
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {1, 2}});

    try {
        learner.OrientVStructure(adjacencies);
        FAIL() << "Expected a missing separating set error";
    } catch (const std::logic_error& error) {
        EXPECT_STREQ("PC-stable internal error: missing separating set for nodes (0, 2).", error.what());
    }
    EXPECT_TRUE(learner.sepset.empty());

    const SeparatingSets expected{{{0, 2}, {}}};
    learner.sepset = expected;
    learner.OrientVStructure(adjacencies);
    EXPECT_EQ(expected, learner.sepset);
    Network& network = *learner.network;
    EXPECT_GE(network.GetDirectedEdge(network.FindNodePtrByIndex(0), network.FindNodePtrByIndex(1)), 0);
    EXPECT_GE(network.GetDirectedEdge(network.FindNodePtrByIndex(2), network.FindNodePtrByIndex(1)), 0);
}

TEST(PCStableCITestCount, CountsFullAndTailWorkPoolBatchesAcrossThreads) {
    Rows rows(100, std::vector<int>(18, 0));
    for (auto row = rows.begin() + 50; row != rows.end(); ++row) {
        row->assign(18, 1);
    }
    BinaryDataset data(rows);
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    Timer timer;

    SeparatingSets expected;
    for (int x = 0; x < data.num_vars; ++x) {
        for (int y = x + 1; y < data.num_vars; ++y) {
            int first_candidate = 0;
            while (first_candidate == x || first_candidate == y) {
                ++first_candidate;
            }
            expected.emplace(NodePair{x, y}, std::set<int>{first_candidate});
        }
    }

    // All 153 marginal edges survive. At depth one, 128 edges are processed
    // in the full work pool batch and 25 in the tail, each done after one CI group.
    const std::uint64_t totals[] = {306, 459, 612};
    for (int group_size : {1, 2, 3}) {
        for (int threads : {1, 2, 4}) {
            for (int run = 0; run < 3; ++run) {
                SCOPED_TRACE(::testing::Message() << "group=" << group_size
                                                  << ", threads=" << threads << ", run=" << run);
                learner.StructLearnByPCStable(&data, threads, group_size, false, &timer, 0);
                EXPECT_EQ(totals[group_size - 1], learner.num_ci_test);
                EXPECT_EQ(expected, learner.sepset);
                EXPECT_TRUE(learner.network->vec_edges.empty());
            }
        }
    }
}

TEST(PCStableWorkPool, RequeuesAcrossFullAndTailBatchesToFindTheSecondEndpointSet) {
    const int components = 51;
    const Rows component_rows = ChainRows(6, {5});
    Rows rows(component_rows.size());
    std::vector<NodePair> edges;
    std::set<NodePair> skeleton;
    SeparatingSets separating_sets;
    for (int component = 0; component < components; ++component) {
        const int offset = 6 * component;
        for (std::size_t row = 0; row < rows.size(); ++row) {
            rows[row].insert(rows[row].end(), component_rows[row].begin(), component_rows[row].end());
        }
        edges.emplace_back(offset, offset + 1);
        edges.emplace_back(offset, offset + 2);
        edges.emplace_back(offset, offset + 3);
        edges.emplace_back(offset + 1, offset + 4);
        edges.emplace_back(offset + 1, offset + 5);
        skeleton.emplace(offset + 1, offset + 5);
        separating_sets.emplace(NodePair{offset, offset + 1}, std::set<int>{offset + 5});
        separating_sets.emplace(NodePair{offset, offset + 2}, std::set<int>{offset + 1});
        separating_sets.emplace(NodePair{offset, offset + 3}, std::set<int>{offset + 1});
        separating_sets.emplace(NodePair{offset + 1, offset + 4}, std::set<int>{offset});
    }

    BinaryDataset data(rows);
    Timer timer;
    for (int threads : {1, 2, 4}) {
        for (int run = 0; run < 3; ++run) {
            SCOPED_TRACE(::testing::Message() << "threads=" << threads << ", run=" << run);
            PCStable learner(new Network(), 0.05);
            learner.AssignNodeInformation(&data);
            auto adjacencies = BuildSkeleton(*learner.network, edges);

            // Per component: four tests on (0,1), two on each of the remaining edges.
            // On (0,1) the first two fail and the second endpoint supplies the separator.
            EXPECT_FALSE(learner.SearchAtDepth(&data, 1, threads, adjacencies, &timer, 2, 0));
            EXPECT_EQ(12u * components, learner.num_ci_test);
            EXPECT_EQ(separating_sets, learner.sepset);
            ExpectLayerSkeleton(*learner.network, adjacencies, skeleton);
        }
    }
}

TEST(PCStableWorkPool, RebuildsCandidatesAndReleasesGeneratorsBetweenPositiveDepths) {
    BinaryDataset data(TwoCauseRows());
    Timer timer;
    for (int threads : {1, 2, 4}) {
        for (int run = 0; run < 3; ++run) {
            SCOPED_TRACE(::testing::Message() << "threads=" << threads << ", run=" << run);
            PCStable learner(new Network(), 0.05);
            learner.AssignNodeInformation(&data);
            auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {0, 2}, {0, 3}, {0, 4}});

            // The replica edge is removed after two tests. Each of the other edges uses three.
            EXPECT_TRUE(learner.SearchAtDepth(&data, 1, threads, adjacencies, &timer, 2, 0));
            EXPECT_EQ(11u, learner.num_ci_test);
            EXPECT_EQ((SeparatingSets{{{0, 2}, {1}}}), learner.sepset);
            ExpectLayerSkeleton(*learner.network, adjacencies, {{0, 1}, {0, 3}, {0, 4}});

            // The remaining three edges each have one set. Only (0,1) separates.
            EXPECT_FALSE(learner.SearchAtDepth(&data, 2, threads, adjacencies, &timer, 2, 0));
            EXPECT_EQ(14u, learner.num_ci_test);
            EXPECT_EQ((SeparatingSets{{{0, 1}, {3, 4}}, {{0, 2}, {1}}}), learner.sepset);
            ExpectLayerSkeleton(*learner.network, adjacencies, {{0, 3}, {0, 4}});
        }
    }
}

TEST(PCStableCITestCount, DirectTestingAccumulatesAndRejectsOverflow) {
    BinaryDataset data(ChainRows(4, {2}));
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    BuildSkeleton(*learner.network, {{0, 1}});
    auto& edge = learner.network->vec_edges.front();
    Timer timer;
    const std::uint64_t int_max = std::numeric_limits<int>::max();
    const auto uint64_max = std::numeric_limits<std::uint64_t>::max();

    for (auto before : {int_max, uint64_max - 2, uint64_max - 1}) {
        ChoiceGenerator choices(2, 1);
        edge.cg = &choices;
        edge.vec_adj = {2, 3};
        learner.num_ci_test = before;
        if (before == uint64_max - 1) {
            EXPECT_THROW(learner.Testing(&data, 1, 0, 0, 1, &timer, 2, 0), std::overflow_error);
            EXPECT_EQ(before, learner.num_ci_test);
        } else {
            EXPECT_TRUE(learner.Testing(&data, 1, 0, 0, 1, &timer, 2, 0));
            EXPECT_EQ(before + 2, learner.num_ci_test);
        }
        edge.cg = nullptr;
    }
}

TEST(PCStableGeneratorOwnership, DiscardsAbandonedChecksAtSearchBoundaries) {
    BinaryDataset data(ChainRows(4, {2}));
    const SeparatingSets layer_sets{{{0, 1}, {2}}, {{0, 3}, {1}}};
    const SeparatingSets full_sets{{{0, 1}, {2}}, {{0, 3}, {}}, {{1, 3}, {}}, {{2, 3}, {}}};
    enum class Next { Destroy, NewLayer, FullRun };

    for (bool switching_endpoint : {false, true}) {
        for (Next action : {Next::Destroy, Next::NewLayer, Next::FullRun}) {
            SCOPED_TRACE(::testing::Message() << "switching=" << switching_endpoint
                                             << ", action=" << static_cast<int>(action));
            PCStable learner(new Network(), 0.05);
            learner.AssignNodeInformation(&data);
            auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {0, 3}, {1, 2}});
            Timer timer;
            ASSERT_TRUE(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0));
            ASSERT_NE(nullptr, learner.network->vec_edges.front().cg);
            if (switching_endpoint) {
                ASSERT_TRUE(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0));
                EXPECT_EQ(ENODE1, learner.network->vec_edges.front().process);
                EXPECT_EQ(nullptr, learner.network->vec_edges.front().cg);
            }
            EXPECT_EQ(1u, learner.num_ci_test);

            if (action == Next::NewLayer) {
                learner.SearchAtDepth(&data, 2, 2, adjacencies, &timer, 1, 0);
                EXPECT_EQ(1u, learner.num_ci_test);
                for (const auto& edge : learner.network->vec_edges) {
                    EXPECT_EQ(nullptr, edge.cg);
                    EXPECT_EQ(NO, edge.process);
                }
                learner.SearchAtDepth(&data, 1, 2, adjacencies, &timer, 1, 0);
                EXPECT_EQ(5u, learner.num_ci_test);
                EXPECT_EQ(layer_sets, learner.sepset);
            } else if (action == Next::FullRun) {
                learner.StructLearnByPCStable(&data, 2, 2, false, &timer, 0);
                EXPECT_EQ(11u, learner.num_ci_test);
                EXPECT_EQ(full_sets, learner.sepset);
            }
        }
    }
}

TEST(PCStableGeneratorOwnership, ExternalGeneratorRemainsBorrowed) {
    BinaryDataset data(ChainRows(4, {2}));
    ChoiceGenerator generator(1, 1);
    {
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}});
        auto& edge = learner.network->vec_edges.front();
        edge.cg = &generator;
        edge.vec_adj = {2};
        Timer timer;

        EXPECT_THROW(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0), std::logic_error);
        EXPECT_THROW(learner.SearchAtDepth(&data, 1, 2, adjacencies, &timer, 1, 0), std::logic_error);
        EXPECT_EQ(0u, learner.num_ci_test);
        ASSERT_EQ(&generator, edge.cg);
        EXPECT_TRUE(learner.Testing(&data, 1, 0, 0, 1, &timer, 1, 0));
        EXPECT_EQ(1u, learner.num_ci_test);
        EXPECT_EQ(&generator, edge.cg);
    }
    EXPECT_TRUE(generator.Next().empty());
}

TEST(PCStableGeneratorOwnership, DiscardsDirectTaskOnCountOverflow) {
    BinaryDataset data(ChainRows(5, {4}));
    const auto max_tests = std::numeric_limits<std::uint64_t>::max();
    for (bool resume : {false, true}) {
        SCOPED_TRACE(resume);
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {0, 2}, {0, 3}, {1, 4}});
        auto& edge = learner.network->vec_edges.front();
        Timer timer;
        if (resume) {
            ASSERT_TRUE(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0));
            ASSERT_NE(nullptr, edge.cg);
        }
        learner.num_ci_test = max_tests;
        EXPECT_THROW(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0), std::overflow_error);
        EXPECT_EQ(max_tests, learner.num_ci_test);
        EXPECT_EQ(nullptr, edge.cg);
        EXPECT_EQ(NO, edge.process);
        EXPECT_FALSE(edge.finish);
        EXPECT_FALSE(edge.need_remove);
        EXPECT_TRUE(edge.vec_adj.empty());

        learner.num_ci_test = 0;
        ASSERT_TRUE(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 1, 0));
        ASSERT_NE(nullptr, edge.cg);
        EXPECT_EQ((std::vector<int>{0}), edge.cg->choice);
    }
}

TEST(PCStableGeneratorOwnership, DiscardsUncommittedFullAndTailRoundsOnCountOverflow) {
    const Rows component_rows = ChainRows(4, {2});
    const auto max_tests = std::numeric_limits<std::uint64_t>::max();
    for (int components : {1, 43}) {
        SCOPED_TRACE(components);
        Rows rows(component_rows.size());
        std::vector<NodePair> edges;
        SeparatingSets expected;
        for (int component = 0; component < components; ++component) {
            int offset = 4 * component;
            for (std::size_t i = 0; i < rows.size(); ++i) {
                rows[i].insert(rows[i].end(), component_rows[i].begin(), component_rows[i].end());
            }
            edges.emplace_back(offset, offset + 1);
            edges.emplace_back(offset, offset + 3);
            edges.emplace_back(offset + 1, offset + 2);
            expected.emplace(NodePair{offset, offset + 1}, std::set<int>{offset + 2});
            expected.emplace(NodePair{offset, offset + 3}, std::set<int>{offset + 1});
        }
        BinaryDataset data(rows);
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        auto adjacencies = BuildSkeleton(*learner.network, edges);
        const auto initial_adjacencies = adjacencies;
        Timer timer;
        learner.num_ci_test = max_tests;

        // Each three-edge component starts with a dependent batch and an independent batch.
        EXPECT_THROW(learner.SearchAtDepth(&data, 1, 4, adjacencies, &timer, 1, 0), std::overflow_error);
        EXPECT_EQ(max_tests, learner.num_ci_test);
        EXPECT_EQ(initial_adjacencies, adjacencies);
        EXPECT_TRUE(learner.sepset.empty());
        EXPECT_EQ(3 * components, learner.network->num_edges);
        for (const auto& edge : learner.network->vec_edges) {
            EXPECT_EQ(nullptr, edge.cg);
            EXPECT_EQ(NO, edge.process);
            EXPECT_FALSE(edge.finish);
            EXPECT_FALSE(edge.need_remove);
            EXPECT_TRUE(edge.vec_adj.empty());
        }

        learner.num_ci_test = 0;
        learner.SearchAtDepth(&data, 1, 4, adjacencies, &timer, 1, 0);
        EXPECT_EQ(static_cast<std::uint64_t>(4 * components), learner.num_ci_test);
        EXPECT_EQ(expected, learner.sepset);
        EXPECT_EQ(components, learner.network->num_edges);
    }
}

TEST(PCStableCellTableSizes, ChecksMarginalsBeforeParallelSearch) {
    using fastpgm::detail::CellTableSizeError;
    const int large = 50000;
    Timer timer;
    for (int nodes : {0, 1, 2}) {
        SCOPED_TRACE(nodes);
        BinaryDataset data(Rows(2, std::vector<int>(nodes, 0)));
        if (nodes > 0) {
            data.num_of_possible_values_of_disc_vars[0] = large;
        }
        PCStable learner(new Network(), 0.05, 1);
        learner.AssignNodeInformation(&data);
        learner.StructLearnByPCStable(&data, 4, 1, false, &timer, 0);
        EXPECT_EQ(nodes == 2 ? 1u : 0u, learner.num_ci_test);
    }

    BinaryDataset data(Rows(2, std::vector<int>(3, 0)));
    data.num_of_possible_values_of_disc_vars = {large, 2, large};
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    EXPECT_THROW(learner.StructLearnByPCStable(&data, 4, 1, false, &timer, 0), CellTableSizeError);
    EXPECT_EQ(0u, learner.num_ci_test);
    EXPECT_TRUE(learner.network->vec_edges.empty());
    EXPECT_TRUE(learner.sepset.empty());
}

TEST(PCStableCellTableSizes, DirectCallsReportGroupedSizeErrorsAndHonorOwnership) {
    using fastpgm::detail::CellTableSizeError;
    BinaryDataset data(ChainRows(5, {2}));
    data.num_of_possible_values_of_disc_vars[3] = std::numeric_limits<int>::max();
    ChoiceGenerator borrowed(2, 1);
    PCStable learner(new Network(), 0.05);
    learner.AssignNodeInformation(&data);
    auto adjacencies = BuildSkeleton(*learner.network, {{0, 1}, {0, 3}, {0, 4}, {1, 2}});
    auto& edge = learner.network->vec_edges.front();
    Timer timer;
    EXPECT_THROW(learner.CheckEdge(&data, adjacencies, 1, 0, &timer, 2, 0), CellTableSizeError);
    EXPECT_EQ(nullptr, edge.cg);
    EXPECT_EQ(NO, edge.process);
    EXPECT_TRUE(edge.vec_adj.empty());
    EXPECT_FALSE(edge.need_remove);
    EXPECT_EQ(0u, learner.num_ci_test);

    edge.cg = &borrowed;
    edge.vec_adj = {3, 4};
    EXPECT_THROW(learner.Testing(&data, 1, 0, 0, 1, &timer, 2, 0), CellTableSizeError);
    EXPECT_EQ(&borrowed, edge.cg);
    EXPECT_EQ(0u, learner.num_ci_test);
    EXPECT_TRUE(learner.sepset.empty());
    edge.cg = nullptr;
}

TEST(PCStableCellTableSizes, FullAndTailRoundsCountOnlyCompletedTestsBeforeSizeError) {
    using fastpgm::detail::CellTableSizeError;
    const Rows component_rows = ChainRows(5, {2});
    for (int components : {1, 33}) {
        SCOPED_TRACE(components);
        Rows rows(component_rows.size());
        std::vector<NodePair> edges;
        SeparatingSets expected;
        for (int component = 0; component < components; ++component) {
            const int offset = 5 * component;
            for (std::size_t i = 0; i < rows.size(); ++i) {
                rows[i].insert(rows[i].end(), component_rows[i].begin(), component_rows[i].end());
            }
            edges.emplace_back(offset, offset + 1);
            edges.emplace_back(offset, offset + 3);
            edges.emplace_back(offset, offset + 4);
            edges.emplace_back(offset + 1, offset + 2);
            expected.emplace(NodePair{offset, offset + 1}, std::set<int>{offset + 2});
            expected.emplace(NodePair{offset, offset + 3}, std::set<int>{offset + 1});
            expected.emplace(NodePair{offset, offset + 4}, std::set<int>{offset + 1});
        }

        BinaryDataset data(rows);
        for (int component = 0; component < components; ++component) {
            data.num_of_possible_values_of_disc_vars[5 * component + 3] = std::numeric_limits<int>::max();
        }
        PCStable learner(new Network(), 0.05);
        learner.AssignNodeInformation(&data);
        auto adjacencies = BuildSkeleton(*learner.network, edges);
        const auto initial_adjacencies = adjacencies;
        Timer timer;

        // Three grouped tasks per component fail; the singleton task still completes.
        EXPECT_THROW(learner.SearchAtDepth(&data, 1, 4, adjacencies, &timer, 2, 0), CellTableSizeError);
        const std::uint64_t completed = components == 1 ? 1 : 32;
        EXPECT_EQ(completed, learner.num_ci_test);
        EXPECT_EQ(initial_adjacencies, adjacencies);
        EXPECT_TRUE(learner.sepset.empty());
        EXPECT_EQ(4 * components, learner.network->num_edges);
        for (const auto& edge : learner.network->vec_edges) {
            EXPECT_EQ(nullptr, edge.cg);
            EXPECT_EQ(NO, edge.process);
            EXPECT_FALSE(edge.finish);
            EXPECT_FALSE(edge.need_remove);
            EXPECT_TRUE(edge.vec_adj.empty());
        }

        data.num_of_possible_values_of_disc_vars.assign(data.num_vars, 2);
        learner.SearchAtDepth(&data, 1, 4, adjacencies, &timer, 2, 0);
        EXPECT_EQ(completed + 8u * components, learner.num_ci_test);
        EXPECT_EQ(expected, learner.sepset);
        EXPECT_EQ(components, learner.network->num_edges);
    }
}

} // namespace
