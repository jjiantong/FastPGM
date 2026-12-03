#include <stdexcept>
#include <vector>

#include "fastpgm/Edge.h"
#include "fastpgm/Network.h"
#include "gtest/gtest.h"

namespace {

void ExpectInitialEdgeState(const Edge& edge) {
    EXPECT_EQ(nullptr, edge.cg);
    EXPECT_FALSE(edge.finish);
    EXPECT_FALSE(edge.need_remove);
    EXPECT_FALSE(edge.is_ordered);
    EXPECT_EQ(NO, edge.process);
    EXPECT_EQ(REVERSIBLE, edge.label);
    EXPECT_TRUE(edge.vec_adj.empty());
}

void ExpectEndpoints(Edge& edge, Node* node1, Node* node2, EndPoint first, EndPoint second) {
    EXPECT_EQ(node1, edge.GetNode1());
    EXPECT_EQ(node2, edge.GetNode2());
    EXPECT_EQ(first, edge.GetEndPoint1());
    EXPECT_EQ(second, edge.GetEndPoint2());
    EXPECT_EQ(first != second, edge.IsDirected());
}

TEST(EdgeInitialization, InitializesAllConstructors) {
    Edge empty;
    ExpectInitialEdgeState(empty);
    ExpectEndpoints(empty, nullptr, nullptr, TAIL, TAIL);

    Node low(1);
    Node high(4);
    Edge forward(&high, &low, TAIL, ARROW);
    Edge reverse(&high, &low, ARROW, TAIL);
    Edge undirected(&high, &low);
    for (const Edge* edge : {&forward, &reverse, &undirected}) {
        ExpectInitialEdgeState(*edge);
    }
    ExpectEndpoints(forward, &high, &low, TAIL, ARROW);
    ExpectEndpoints(reverse, &high, &low, ARROW, TAIL);
    ExpectEndpoints(undirected, &low, &high, TAIL, TAIL);
}

TEST(EdgeInitialization, CopyAndAssignmentPreserveExistingState) {
    Node low(1);
    Node high(4);
    ChoiceGenerator generator(4, 2);
    Edge source(&high, &low, TAIL, ARROW);
    source.cg = &generator;
    source.finish = true;
    source.need_remove = true;
    source.is_ordered = true;
    source.process = NODE2;
    source.label = COMPELLED;
    source.vec_adj = {1, 2};

    Edge copied(source);
    Edge assigned;
    assigned = source;
    source.vec_adj[0] = 3;

    for (Edge* edge : {&copied, &assigned}) {
        ExpectEndpoints(*edge, &high, &low, TAIL, ARROW);
        EXPECT_EQ(&generator, edge->cg);
        EXPECT_TRUE(edge->finish);
        EXPECT_TRUE(edge->need_remove);
        EXPECT_TRUE(edge->is_ordered);
        EXPECT_EQ(NODE2, edge->process);
        EXPECT_EQ(COMPELLED, edge->label);
        EXPECT_EQ((std::vector<int>{1, 2}), edge->vec_adj);
    }
}

TEST(CompleteGraphArithmetic, StoresEveryPairAtItsExpectedIndex) {
    for (int count : {0, 1, 2, 4, 17, 64, 257}) {
        SCOPED_TRACE(count);
        std::vector<Node*> nodes;
        int expected_count = 0;
        for (int i = 0; i < count; ++i) {
            nodes.push_back(new Node(i));
            expected_count += i;
        }
        Network network(nodes, "complete");
        network.GenerateUndirectedCompleteGraph();

        EXPECT_EQ(expected_count, network.num_edges);
        ASSERT_EQ(static_cast<std::size_t>(expected_count), network.vec_edges.size());
        int index = 0;
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j, ++index) {
                auto& edge = network.vec_edges.at(index);
                ExpectEndpoints(edge, nodes[i], nodes[j], TAIL, TAIL);
                if (index == 0 || index == expected_count / 2 || index == expected_count - 1) {
                    ExpectInitialEdgeState(edge);
                    EXPECT_EQ(index, network.GetUndirectedEdge(nodes[j], nodes[i]));
                }
            }
        }
        EXPECT_EQ(expected_count, index);
    }
}

TEST(CompleteGraphArithmetic, RejectsUnrepresentableEdgeCountBeforeResize) {
    Network network({new Node(0), new Node(1)}, "complete");
    network.GenerateUndirectedCompleteGraph();
    const auto* storage = network.vec_edges.data();
    const auto capacity = network.vec_edges.capacity();

    // This count requires more than INT_MAX edges on the supported platforms.
    network.num_nodes = 65537;
    EXPECT_THROW(network.GenerateUndirectedCompleteGraph(), std::length_error);
    network.num_nodes = 2;

    EXPECT_EQ(1, network.num_edges);
    EXPECT_EQ(1u, network.vec_edges.size());
    EXPECT_EQ(capacity, network.vec_edges.capacity());
    EXPECT_EQ(storage, network.vec_edges.data());
}

} // namespace
