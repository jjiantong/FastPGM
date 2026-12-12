#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <unistd.h>

#include "fastpgm/structure_learning/BNSLComparison.h"
#include "fastpgm/structure_learning/PCStable.h"
#include "gtest/gtest.h"

namespace {

using Mode = BNSLComparison::Mode;

class PCStableOutput : public testing::Test {
protected:
    PCStable learner{new Network(), 0.05};
    Network& graph = *learner.network;
    char path[128] = {};

    void SetUp() override {
        const auto name = testing::TempDir() + "fastpgm-structure-XXXXXX";
        ASSERT_LT(name.size(), sizeof(path));
        std::copy(name.begin(), name.end(), path);
        const int fd = mkstemp(path);
        ASSERT_GE(fd, 0);
        close(fd);
    }

    void TearDown() override {
        std::remove(path);
    }

    static void AddNodes(Network& network, const std::vector<std::string>& names) {
        for (const auto& name : names) {
            auto node = std::make_unique<DiscreteNode>(network.num_nodes);
            node->SetDomainSize(2);
            node->node_name = name;
            network.map_idx_node_ptr.emplace(network.num_nodes++, node.release());
        }
    }

    std::string Save() {
        learner.SaveBNStructure(path);
        const std::ifstream input(path);
        return {std::istreambuf_iterator<char>(input.rdbuf()), std::istreambuf_iterator<char>()};
    }
};

TEST_F(PCStableOutput, WritesHeaderForEverySizeOfEdgelessGraph) {
    for (int nodes : {0, 1, 2, 3}) {
        if (nodes > 0) {
            AddNodes(graph, {std::to_string(nodes)});
        }
        EXPECT_TRUE(graph.IsDAG());
        EXPECT_EQ("number of nodes = " + std::to_string(nodes) + ", number of edges = 0\n", Save());
        EXPECT_TRUE(graph.topo_ord.empty());
    }
}

TEST_F(PCStableOutput, SavesMixedGraphWhenItsFirstEdgeIsDirected) {
    AddNodes(graph, {"A", "B", "C"});
    ASSERT_TRUE(graph.AddDirectedEdge(0, 1));
    graph.AddUndirectedEdge(1, 2);
    graph.num_edges = 2;
    EXPECT_FALSE(graph.IsDAG());
    EXPECT_EQ("number of nodes = 3, number of edges = 2\n0: A/v0 -> B/v1\n1: B/v1 -- C/v2\n", Save());
}

TEST_F(PCStableOutput, ScoresEdgelessReversedAndFullyDirectedGraphs) {
    Network reference;
    AddNodes(reference, {"A"});
    AddNodes(graph, {"A"});
    EXPECT_EQ(0, BNSLComparison(&reference, &graph).GetSHD(Mode::CPDAG));
    EXPECT_EQ(0, BNSLComparison(&reference, &graph).GetSHD(Mode::DAG));

    AddNodes(reference, {"B"});
    AddNodes(graph, {"B"});
    ASSERT_TRUE(reference.AddDirectedEdge(0, 1));
    BNSLComparison comparison(&reference, &graph);
    EXPECT_EQ(1, comparison.GetSHD(Mode::CPDAG));
    ASSERT_TRUE(graph.AddDirectedEdge(1, 0));
    EXPECT_EQ(1, comparison.GetSHD(Mode::DAG));
    ASSERT_TRUE(graph.DeleteDirectedEdge(1, 0));
    ASSERT_TRUE(graph.AddDirectedEdge(0, 1));
    EXPECT_EQ(0, comparison.GetSHD(Mode::DAG));
    EXPECT_EQ(1, comparison.GetSHD(Mode::CPDAG));

    ASSERT_TRUE(graph.DeleteDirectedEdge(0, 1));
    graph.AddUndirectedEdge(0, 1);
    reference.vec_edges.front().label = COMPELLED;
    reference.vec_edges.front().is_ordered = true;
    for (int run = 0; run < 2; ++run) {
        EXPECT_EQ(0, comparison.GetSHD(Mode::CPDAG));
        EXPECT_EQ(1, comparison.GetSHD(Mode::DAG));
    }
    EXPECT_EQ(TAIL, reference.vec_edges.front().end_point1);
    EXPECT_EQ(ARROW, reference.vec_edges.front().end_point2);
    EXPECT_EQ(COMPELLED, reference.vec_edges.front().label);
    EXPECT_TRUE(reference.vec_edges.front().is_ordered);
    EXPECT_EQ(std::set<int>{1}, reference.FindNodePtrByIndex(0)->set_children_indexes);
    EXPECT_EQ(std::set<int>{0}, reference.FindNodePtrByIndex(1)->set_parent_indexes);
    EXPECT_TRUE(reference.topo_ord.empty());
    ASSERT_TRUE(graph.DeleteUndirectedEdge(0, 1));
    ASSERT_TRUE(graph.AddDirectedEdge(0, 1));
    EXPECT_EQ(0, comparison.GetSHD(Mode::DAG));
}

TEST_F(PCStableOutput, LabelsAllThreeIncomingArrowsOfAnUnshieldedCollider) {
    AddNodes(graph, {"A", "B", "C", "D"});
    for (int parent : {0, 1, 2}) {
        ASSERT_TRUE(graph.AddDirectedEdge(parent, 3));
    }
    auto local = graph.OrderEdge();
    graph.FindCompelled(local);
    ASSERT_EQ(3u, local.size());
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(2 - i, local[i].node1->GetNodeIndex());
        EXPECT_EQ(3, local[i].node2->GetNodeIndex());
        EXPECT_EQ(COMPELLED, local[i].label);
        EXPECT_TRUE(local[i].is_ordered);
        EXPECT_EQ(REVERSIBLE, graph.vec_edges[i].label);
        EXPECT_FALSE(graph.vec_edges[i].is_ordered);
    }
}

TEST_F(PCStableOutput, AlignsNamesAndUsesOnlyTheTrainingColumnsForSHD) {
    Network reference;
    AddNodes(reference, {"X", "ROOT"});
    AddNodes(graph, {"ROOT", "X", "ROOT"});
    ASSERT_TRUE(reference.AddDirectedEdge(0, 1));
    ASSERT_TRUE(graph.AddDirectedEdge(1, 0));
    ASSERT_TRUE(graph.AddDirectedEdge(2, 1));
    EXPECT_EQ(0, BNSLComparison(&reference, &graph, {"ROOT", "X"}).GetSHD(Mode::DAG));
    EXPECT_THROW(BNSLComparison(&reference, &graph, {"ROOT", "missing"}), fastpgm::SHDVariableError);
    EXPECT_THROW(BNSLComparison(&reference, &graph, {"ROOT"}), fastpgm::SHDVariableError);
    EXPECT_THROW(BNSLComparison(&reference, &graph, {"ROOT", "ROOT"}), fastpgm::SHDVariableError);
    reference.FindNodePtrByIndex(1)->node_name = "X";
    EXPECT_THROW(BNSLComparison(&reference, &graph, {"ROOT", "X"}), fastpgm::SHDVariableError);
}

} // namespace
