#include <iterator>
#include <tuple>

#include "fastpgm/structure_learning/PCStable.h"
#include "gtest/gtest.h"

namespace {

using Arc = std::tuple<int, int, bool>; // Stored endpoints and whether the edge is directed.

class PCStableOrientation : public testing::Test {
protected:
    PCStable learner{new Network(), 0.05};
    Network& graph = *learner.network;
    std::map<int, std::map<int, double>> adjacencies;

    void BuildGraph(int nodes, const std::vector<Arc>& edges) {
        graph.num_nodes = nodes;
        for (int i = 0; i < nodes; ++i) {
            auto* node = new DiscreteNode(i);
            node->SetDomainSize(2);
            graph.map_idx_node_ptr.emplace(i, node);
            adjacencies[i];
        }
        for (const auto& edge : edges) {
            const int from = std::get<0>(edge);
            const int to = std::get<1>(edge);
            if (std::get<2>(edge)) {
                ASSERT_TRUE(graph.AddDirectedEdge(from, to));
            } else {
                graph.AddUndirectedEdge(from, to);
            }
            adjacencies[from][to] = adjacencies[to][from] = 1.0;
        }
        graph.num_edges = static_cast<int>(edges.size());
    }

    std::vector<Arc> Edges() {
        std::vector<Arc> edges;
        for (auto& edge : graph.vec_edges) {
            EXPECT_EQ(TAIL, edge.GetEndPoint1());
            edges.emplace_back(edge.GetNode1()->GetNodeIndex(), edge.GetNode2()->GetNodeIndex(), edge.IsDirected());
        }
        return edges;
    }

    void ExpectGraph(const std::vector<Arc>& expected, bool same_order = false) {
        const auto stored = Edges();
        if (same_order) {
            EXPECT_EQ(expected, stored);
        } else {
            EXPECT_TRUE(std::is_permutation(expected.begin(), expected.end(), stored.begin(), stored.end()));
        }
        EXPECT_TRUE(std::is_partitioned(stored.begin(), stored.end(), [](const Arc& edge) {
            return !std::get<2>(edge);
        }));
        EXPECT_EQ(expected.size(), static_cast<std::size_t>(graph.num_edges));
        std::set<std::pair<int, int>> pairs;
        std::vector<std::set<int>> parents(graph.num_nodes), children(graph.num_nodes);
        for (const auto& edge : stored) {
            const int from = std::get<0>(edge);
            const int to = std::get<1>(edge);
            EXPECT_TRUE(pairs.emplace(std::minmax(from, to)).second) << from << " and " << to;
            if (std::get<2>(edge)) {
                parents[to].insert(from);
                children[from].insert(to);
            }
        }
        for (int node = 0; node < graph.num_nodes; ++node) {
            EXPECT_EQ(parents[node], graph.GetParentIdxesOfNode(node));
            EXPECT_EQ(children[node], graph.GetChildrenIdxesOfNode(node));
        }
    }

    std::set<std::tuple<int, int, int>> UnshieldedColliders() {
        std::set<std::tuple<int, int, int>> colliders;
        for (int node = 0; node < graph.num_nodes; ++node) {
            const auto parents = graph.GetParentIdxesOfNode(node);
            for (auto left = parents.begin(); left != parents.end(); ++left) {
                for (auto right = std::next(left); right != parents.end(); ++right) {
                    if (!adjacencies.at(*left).count(*right)) {
                        colliders.emplace(*left, node, *right);
                    }
                }
            }
        }
        return colliders;
    }
};

TEST_F(PCStableOrientation, SeparatingSetKeepsChainUnoriented) {
    const std::vector<Arc> edges{{0, 1, false}, {1, 2, false}};
    BuildGraph(3, edges);
    learner.sepset[{0, 2}] = {1};
    learner.OrientVStructure(adjacencies);
    learner.OrientImplied(adjacencies);
    ExpectGraph(edges);
}

TEST_F(PCStableOrientation, SeparatingSetKeepsFork) {
    const std::vector<Arc> edges{{1, 0, true}, {1, 2, true}};
    BuildGraph(3, edges);
    learner.sepset[{0, 2}] = {1};
    learner.OrientVStructure(adjacencies);
    learner.OrientImplied(adjacencies);
    ExpectGraph(edges);
}

TEST_F(PCStableOrientation, OrientsColliderAndLeavesRepeatedRequestsUnchanged) {
    BuildGraph(3, {{0, 1, false}, {1, 2, false}});
    learner.sepset[{0, 2}] = {};
    const std::vector<Arc> expected{{0, 1, true}, {2, 1, true}};
    learner.OrientVStructure(adjacencies);
    ExpectGraph(expected);
    const auto before = Edges();
    learner.OrientVStructure(adjacencies);
    learner.OrientImplied(adjacencies);
    ExpectGraph(before, true);
}

TEST_F(PCStableOrientation, ColliderCanReverseAnArcWhenBothArrowsAreAcyclic) {
    BuildGraph(4, {{0, 1, false}, {1, 2, true}, {3, 2, true}});
    learner.sepset[{0, 2}] = {};
    learner.sepset[{1, 3}] = {2};
    learner.OrientVStructure(adjacencies);
    ExpectGraph({{0, 1, true}, {2, 1, true}, {3, 2, true}});
    const auto* node = graph.FindNodePtrByIndex(2);
    const std::set<DiscreteConfig> expected_configurations{{{3, 0}}, {{3, 1}}};
    EXPECT_EQ(std::vector<int>{3}, node->vec_disc_parent_indexes);
    EXPECT_EQ(expected_configurations, node->set_discrete_parents_combinations);
}

TEST_F(PCStableOrientation, ColliderChecksCyclesWithBothReverseArcsExcluded) {
    // b=1 has a=0 and c=2 as children. The only indirect path to a starts via c.
    BuildGraph(4, {{1, 0, true}, {1, 2, true}, {2, 3, true}, {3, 0, true}});
    learner.sepset[{0, 2}] = {3};
    learner.sepset[{1, 3}] = {0, 2};
    learner.OrientVStructure(adjacencies);
    ExpectGraph({{0, 1, true}, {2, 1, true}, {2, 3, true}, {3, 0, true}});
}

TEST_F(PCStableOrientation, DeletingDiscreteParentsKeepsExactlyTheRemainingConfigurations) {
    BuildGraph(4, {{0, 3, true}, {1, 3, true}, {2, 3, true}});
    const auto* child = graph.FindNodePtrByIndex(3);
    ASSERT_TRUE(graph.DeleteDirectedEdge(1, 3));
    EXPECT_EQ((std::set<int>{0, 2}), child->set_parent_indexes);
    EXPECT_EQ((std::vector<int>{0, 2}), child->vec_disc_parent_indexes);
    EXPECT_EQ((std::set<DiscreteConfig>{{{0, 0}, {2, 0}}, {{0, 0}, {2, 1}},
                                         {{0, 1}, {2, 0}}, {{0, 1}, {2, 1}}}),
              child->set_discrete_parents_combinations);
    EXPECT_TRUE(graph.FindNodePtrByIndex(1)->set_children_indexes.empty());
    EXPECT_EQ(std::set<int>{3}, graph.FindNodePtrByIndex(0)->set_children_indexes);
    EXPECT_EQ(std::set<int>{3}, graph.FindNodePtrByIndex(2)->set_children_indexes);

    ASSERT_TRUE(graph.DeleteDirectedEdge(0, 3));
    EXPECT_EQ((std::set<DiscreteConfig>{{{2, 0}}, {{2, 1}}}), child->set_discrete_parents_combinations);
    ASSERT_TRUE(graph.DeleteDirectedEdge(2, 3));
    EXPECT_TRUE(child->set_parent_indexes.empty());
    EXPECT_TRUE(child->vec_disc_parent_indexes.empty());
    EXPECT_EQ(std::set<DiscreteConfig>{DiscreteConfig{}}, child->set_discrete_parents_combinations);
    EXPECT_TRUE(graph.FindNodePtrByIndex(0)->set_children_indexes.empty());
    EXPECT_TRUE(graph.FindNodePtrByIndex(2)->set_children_indexes.empty());
}

TEST_F(PCStableOrientation, MeekRuleOnePropagatesAlongTwoEdges) {
    BuildGraph(4, {{1, 2, false}, {2, 3, false}, {0, 1, true}});
    learner.OrientImplied(adjacencies);
    const std::vector<Arc> expected{{0, 1, true}, {1, 2, true}, {2, 3, true}};
    ExpectGraph(expected);
    const auto before = Edges();
    learner.OrientImplied(adjacencies);
    ExpectGraph(before, true);
}

TEST_F(PCStableOrientation, RepeatedPublicMeekRuleDoesNotAddAnArc) {
    BuildGraph(3, {{1, 2, false}, {0, 1, true}});
    ASSERT_TRUE(learner.Rule1(adjacencies, 1, 2));
    const auto before = Edges();
    EXPECT_FALSE(learner.Rule1(adjacencies, 1, 2));
    ExpectGraph(before, true);
}

TEST_F(PCStableOrientation, MeekRuleThreeOrientsEdgeTowardCommonChild) {
    BuildGraph(4, {{1, 3, false}, {0, 1, false}, {1, 2, false}, {2, 0, true}, {3, 0, true}});
    learner.OrientImplied(adjacencies);
    ExpectGraph({{1, 2, false}, {1, 3, false}, {2, 0, true}, {3, 0, true}, {1, 0, true}});
    const auto stored = Edges();
    ASSERT_EQ(5u, stored.size());
    EXPECT_EQ((Arc{1, 3, false}), stored[0]);
    EXPECT_EQ((Arc{1, 2, false}), stored[1]);
}

TEST_F(PCStableOrientation, ColliderCycleRestoresBothUndirectedEdges) {
    BuildGraph(4, {{0, 1, false}, {1, 2, false}, {1, 3, true}, {3, 2, true}});
    learner.sepset[{0, 2}] = {};
    learner.sepset[{0, 3}] = {1};
    const auto before = Edges();
    learner.OrientVStructure(adjacencies);
    ExpectGraph(before, true);
}

TEST_F(PCStableOrientation, ColliderCycleKeepsReverseArcAndParentOrder) {
    BuildGraph(5, {{1, 2, false}, {1, 0, true}, {4, 0, true}, {1, 3, true}, {3, 2, true}});
    learner.sepset[{0, 2}] = {};
    learner.sepset[{0, 3}] = {1};
    learner.sepset[{1, 4}] = {0};
    const auto before = Edges();
    const auto* node = graph.FindNodePtrByIndex(0);
    const auto parents_before = node->vec_disc_parent_indexes;
    const auto configurations_before = node->set_discrete_parents_combinations;
    learner.OrientVStructure(adjacencies);
    ExpectGraph(before, true);
    EXPECT_EQ(parents_before, node->vec_disc_parent_indexes);
    EXPECT_EQ(configurations_before, node->set_discrete_parents_combinations);
}

TEST_F(PCStableOrientation, MeekCycleLeavesTheCandidateForTheOtherDirection) {
    BuildGraph(4, {{1, 2, false}, {0, 1, true}, {2, 3, true}, {3, 1, true}});
    const auto before = Edges();
    EXPECT_FALSE(learner.Rule1(adjacencies, 1, 2));
    ExpectGraph(before, true);
    learner.OrientImplied(adjacencies);
    ExpectGraph({{0, 1, true}, {2, 3, true}, {3, 1, true}, {2, 1, true}});
}

TEST_F(PCStableOrientation, ConsistentlyExtendsAnUndirectedChain) {
    BuildGraph(3, {{0, 1, false}, {1, 2, false}});
    graph.topo_ord = {0, 1, 2};
    learner.DirectLeftEdges(adjacencies);
    ExpectGraph({{1, 0, true}, {2, 1, true}}, true);
    EXPECT_TRUE(UnshieldedColliders().empty());
    EXPECT_FALSE(graph.ContainCircle());
    EXPECT_EQ((std::vector<int>{2, 1, 0}), graph.GetTopoOrd());
}

TEST_F(PCStableOrientation, ExtendsMixedGraphWithoutChangingItsUnshieldedColliders) {
    BuildGraph(7, {{0, 3, false}, {1, 3, false}, {2, 3, false}, {5, 6, false},
                   {1, 0, true}, {2, 0, true}, {4, 5, true}});
    const auto colliders = UnshieldedColliders();
    ASSERT_EQ((std::set<std::tuple<int, int, int>>{{1, 0, 2}}), colliders);
    learner.DirectLeftEdges(adjacencies);
    ExpectGraph({{3, 0, true}, {3, 1, true}, {3, 2, true}, {5, 6, true},
                 {1, 0, true}, {2, 0, true}, {4, 5, true}}, true);
    EXPECT_EQ(colliders, UnshieldedColliders());
    EXPECT_FALSE(graph.ContainCircle());
}

TEST_F(PCStableOrientation, RejectsChordlessCycleWithoutCommittingAnotherComponent) {
    // The two-node component is eligible first, before the remaining four-cycle blocks the extension.
    BuildGraph(6, {{0, 1, false}, {2, 3, false}, {3, 4, false}, {4, 5, false}, {2, 5, false}});
    const auto before = Edges();
    EXPECT_THROW(learner.DirectLeftEdges(adjacencies), fastpgm::ConsistentExtensionError);
    ExpectGraph(before, true);
    for (const auto& entry : graph.map_idx_node_ptr) {
        EXPECT_TRUE(entry.second->vec_disc_parent_indexes.empty());
        EXPECT_EQ(std::set<DiscreteConfig>{DiscreteConfig{}}, entry.second->set_discrete_parents_combinations);
    }
}

} // namespace
