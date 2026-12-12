//
// Created by jjt on 2021/6/23.
//

#ifndef BAYESIANNETWORK_PCSTABLE_H
#define BAYESIANNETWORK_PCSTABLE_H

#include "fastpgm/common.h"
#include "StructureLearning.h"
#include "fastpgm/structure_learning/IndependenceTest.h"
#include "fastpgm/ChoiceGenerator.h"
#include "fastpgm/Timer.h"
#include "fastpgm/test_common.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <stack>

/**
 * @brief: Implementation the PC-stable (Peter & Clark) algorithm
 * PC: Chapter 6 of Spirtes, Glymour, and Scheines, "Causation, Prediction, and Search," 2nd edition,
 *     with a modified rule set in step D due to Chris Meek,
 *     see Chris Meek (1995), "Causal inference and causal explanation with background knowledge."
 * PC-stable: Colombo and Maathuis, "Order-independent constraint-based causal structure learning."
 */
class PCStable : public StructureLearning {
public:
    int depth = 1000; // The maximum number of nodes conditioned on in the search. The default it 1000.
    std::uint64_t num_ci_test; // Reset at the start of each complete learning run.
    double alpha;
    // Separating sets for removed edges, keyed by ascending endpoint indices.
    // An empty value records marginal independence. An absent key has no recorded separating set.
    map<pair<int, int>, set<int>> sepset;

    PCStable(Network *net, double a, int d = 1000);
    ~PCStable();
    PCStable(const PCStable&) = delete;
    PCStable& operator=(const PCStable&) = delete;

    virtual void StructLearnCompData(Dataset *dts, int group_size, int num_threads,
                                     bool dag, bool save_struct, bool add_root, string struct_file, int verbose);
    void StructLearnByPCStable(Dataset *dts, int num_threads, int group_size, bool dag,
                               Timer *timer, int verbose);
    // Requires positive c_depth, group_size, and num_threads. Depth zero is handled by StructLearnByPCStable().
    // Discards pending CheckEdge() tasks. Detach any external generators before entering the layer.
    bool SearchAtDepth(Dataset *dts, int c_depth, int num_threads, map<int, map<int, double>> &adjacencies,
                       Timer *timer, int group_size, int verbose);

    // Requires positive c_depth and group_size, and a fresh edge or a pending CheckEdge() task.
    // While it returns true, keep the edge index, depth, adjacencies and task state unchanged.
    // Starting a layer or full learning run, or destroying the learner, discards pending tasks.
    bool CheckEdge(Dataset *dts, const map<int, map<int, double>> &adjacencies, int c_depth,
                   int edge_id, Timer *timer, int group_size, int verbose);
    int FindAdjacencies(const map<int, map<int, double>> &adjacencies, int edge_id, int x_idx, int y_idx);
    // Requires positive c_depth and group_size and a valid edge index with a caller-owned generator
    // prepared for c_depth. Detach the generator before the edge enters another search.
    bool Testing(Dataset *dts, int c_depth, int edge_id, int x_idx, int y_idx, Timer *timer, int group_size, int verbose);
    int FreeDegree(const map<int, map<int, double>> &adjacencies);

    void OrientVStructure(const map<int, map<int, double>> &adjacencies);
    void OrientImplied(const map<int, map<int, double>> &adjacencies);
    bool Rule1(const map<int, map<int, double>> &adjacencies, int b_idx, int c_idx);
    bool Rule2(const map<int, map<int, double>> &adjacencies, int a_idx, int c_idx);
    bool Rule3(const map<int, map<int, double>> &adjacencies, int d_idx, int a_idx);
    bool R3Helper(const map<int, map<int, double>> &adjacencies, int a_idx, int d_idx, int b_idx, int c_idx);

private:
    bool OrientUndirectedEdge(int parent, int child);
    bool MatchesRule1(const map<int, map<int, double>> &adjacencies, int b_idx, int c_idx);
    bool MatchesRule2(const map<int, map<int, double>> &adjacencies, int a_idx, int c_idx);
    bool MatchesRule3(const map<int, map<int, double>> &adjacencies, int d_idx, int a_idx);

    std::map<int, std::unique_ptr<ChoiceGenerator>> pending_edge_checks;

    void DiscardPendingEdgeChecks() noexcept;
    void AddCiTests(std::uint64_t count);
    bool CheckEdgeImpl(Dataset *dts, const map<int, map<int, double>> &adjacencies, int c_depth,
                       int edge_id, Timer *timer, int group_size, int verbose, int &tests_executed);
    bool TestingImpl(Dataset *dts, int c_depth, int edge_idx, int x_idx, int y_idx,
                     Timer *timer, int group_size, int verbose, int &tests_executed);
};

#endif //BAYESIANNETWORK_PCSTABLE_H
