//
// Created by jjt on 2021/7/10.
//

#include "fastpgm/structure_learning/BNSLComparison.h"

namespace {

enum class EdgeState { Absent, Undirected, Forward, Reverse };

// Interpret endpoints relative to the pair being compared, independently of storage order.
EdgeState PairState(const vector<Edge>& edges, const Node* first, const Node* second) {
    for (const auto& edge : edges) {
        if ((edge.node1 == first && edge.node2 == second) ||
            (edge.node1 == second && edge.node2 == first)) {
            if (edge.end_point1 == edge.end_point2) {
                return EdgeState::Undirected;
            }
            const Node* head = edge.end_point1 == ARROW ? edge.node1 : edge.node2;
            return head == second ? EdgeState::Forward : EdgeState::Reverse;
        }
    }
    return EdgeState::Absent;
}

} // namespace

BNSLComparison::BNSLComparison(Network* true_graph, Network* learned_graph)
    : true_graph(true_graph), learned_graph(learned_graph) {}

BNSLComparison::BNSLComparison(Network* true_graph, Network* learned_graph,
                               const vector<string>& training_variables)
    : true_graph(true_graph), learned_graph(learned_graph), align_by_name(true) {
    map<string, int> reference_by_name;
    for (const auto& entry : true_graph->map_idx_node_ptr) {
        const auto& name = entry.second->node_name;
        if (!reference_by_name.emplace(name, entry.first).second) {
            throw fastpgm::SHDVariableError("SHD: duplicate reference variable '" + name + "'.");
        }
    }

    set<string> seen;
    reference_indexes.reserve(training_variables.size());
    for (const auto& name : training_variables) {
        if (!seen.insert(name).second) {
            throw fastpgm::SHDVariableError("SHD: duplicate training variable '" + name + "'.");
        }
        const auto found = reference_by_name.find(name);
        if (found == reference_by_name.end()) {
            throw fastpgm::SHDVariableError("SHD: training variable '" + name + "' is missing from the reference graph.");
        }
        reference_indexes.push_back(found->second);
    }
    for (const auto& entry : reference_by_name) {
        if (!seen.count(entry.first)) {
            throw fastpgm::SHDVariableError("SHD: reference variable '" + entry.first + "' is missing from the training data.");
        }
    }
}

int BNSLComparison::GetSHD() {
    return GetSHD(learned_graph->IsDAG() ? Mode::DAG : Mode::CPDAG);
}

int BNSLComparison::GetSHD(Mode mode) {
    vector<Edge> cpdag;
    if (mode == Mode::CPDAG) {
        cpdag = true_graph->OrderEdge();
        true_graph->FindCompelled(cpdag);
        for (auto& edge : cpdag) {
            if (edge.label == REVERSIBLE) {
                edge.end_point1 = TAIL;
                edge.end_point2 = TAIL;
            }
        }
    }
    const auto& reference_edges = mode == Mode::CPDAG ? cpdag : true_graph->vec_edges;
    const int scored_nodes = align_by_name ? static_cast<int>(reference_indexes.size()) : learned_graph->num_nodes;

    int error = 0;
    for (int i = 0; i < scored_nodes; ++i) {
        for (int j = i + 1; j < scored_nodes; ++j) {
            error += ComparePair(reference_edges, i, j);
        }
    }
    return error;
}

int BNSLComparison::GetSHDOneEdge(int index1, int index2) {
    return ComparePair(true_graph->vec_edges, index1, index2);
}

int BNSLComparison::ComparePair(const vector<Edge>& reference_edges, int index1, int index2) {
    const int ref1 = align_by_name ? reference_indexes.at(index1) : index1;
    const int ref2 = align_by_name ? reference_indexes.at(index2) : index2;
    return PairState(reference_edges, true_graph->FindNodePtrByIndex(ref1), true_graph->FindNodePtrByIndex(ref2)) !=
           PairState(learned_graph->vec_edges,
                     learned_graph->FindNodePtrByIndex(index1), learned_graph->FindNodePtrByIndex(index2));
}
