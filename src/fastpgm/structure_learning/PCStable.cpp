//
// Created by jjt on 2021/6/23.
//

#include "fastpgm/structure_learning/PCStable.h"
#include "../PCStableParameters.h"
#include "CellTableDimensions.h"
#include "PCStableBatch.h"

#include <limits>
#include <stdexcept>

namespace {

// Workers report a length failure through the task result slot. Only the caller throws.
constexpr int kConditioningBatchTooLarge = -1;
constexpr int kCellTableTooLarge = -2;

void CheckCITaskSize(int status) {
    if (status == kConditioningBatchTooLarge) {
        throw std::length_error("PC-stable: flattened conditioning batch exceeds the int index range or vector capacity.");
    }
    if (status == kCellTableTooLarge) {
        throw fastpgm::detail::CellTableSizeError(
                "PC-stable: conditional contingency table dimensions must be positive and fit the supported size range.");
    }
}

void ValidateMarginalTableSizes(const Dataset *dts, int num_nodes) {
    if (num_nodes < 2) {
        return;
    }
    // The initial complete graph includes the pair of distinct nodes with the largest cardinalities.
    int largest = 0;
    int second_largest = 0;
    for (int node = 0; node < num_nodes; ++node) {
        const int cardinality = fastpgm::detail::CheckedCardinality(dts->num_of_possible_values_of_disc_vars.at(node));
        if (cardinality >= largest) {
            second_largest = largest;
            largest = cardinality;
        } else if (cardinality > second_largest) {
            second_largest = cardinality;
        }
    }
    fastpgm::detail::CheckedMarginalTableElements(largest, second_largest);
}

void ClearEdgeSearchState(Edge &edge) noexcept {
    edge.cg = nullptr;
    edge.process = NO;
    edge.finish = false;
    edge.need_remove = false;
    edge.vec_adj.clear();
}

} // namespace

PCStable::PCStable(Network *net, double a, int d) {
    network = net;
    num_ci_test = 0;
    depth = d;
    alpha = a;
}

PCStable::~PCStable() {
    DiscardPendingEdgeChecks();
    SAFE_DELETE(network);
}

void PCStable::DiscardPendingEdgeChecks() noexcept {
    for (const auto &pending : pending_edge_checks) {
        if (static_cast<std::size_t>(pending.first) < network->vec_edges.size()) {
            auto &edge = network->vec_edges[pending.first];
            if (edge.cg == pending.second.get()) {
                ClearEdgeSearchState(edge);
            }
        }
    }
    pending_edge_checks.clear();
}

void PCStable::AddCiTests(std::uint64_t count) {
    if (count > std::numeric_limits<std::uint64_t>::max() - num_ci_test) {
        throw std::overflow_error("PC-stable CI test count exceeds the uint64_t range.");
    }
    num_ci_test += count;
}

/**
 * Reference:
 *      Jiang, Jiantong, Zeyi Wen, and Ajmal Mian.
 *      "Fast parallel Bayesian network structure learning."
 *      (IPDPS 2022).
 * implements the algorithm Fast-BNS for structure learning as described in the paper.
 */
void PCStable::StructLearnCompData(Dataset *dts, int group_size, int num_threads,
                                   bool dag, bool add_root, bool save_struct, string struct_file, int verbose) {
    fastpgm::detail::ValidatePCStableParameters(group_size, num_threads);
    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n'
             << "Structure learning with PC-Stable..." << endl;
    }

    Timer learning_timer;
    Timer *timer = &learning_timer;
    // record time
    timer->Start("pc-stable");
    DiscardPendingEdgeChecks();
    network->ClearGraph();
    AssignNodeInformation(dts);
    StructLearnByPCStable(dts, num_threads, group_size, dag, timer, verbose);
    timer->Stop("pc-stable");

    if (add_root) {
        cout << "--------------------------------------------------" << '\n'
             << "Handling multiple independent sub-graphs..." << endl;
        cout << "Finding roots for sub-graphs and adding the ROOT... " << endl;
        vector<int> roots = FindRootsInDAGForest();
        AddRootNode(roots);
        cout << "roots: ";
        for (int i = 0; i < roots.size(); ++i) {
            cout << roots[i] << ", ";
        }
        cout << endl;
    }
    if (save_struct) {
        SaveBNStructure(struct_file);
    }

    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n';
        cout << "# of CI-tests = " << num_ci_test << endl;
        timer->Print("pc-stable step 0");
        cout << " (" << timer->time["pc-stable step 0"] / timer->time["pc-stable"] * 100 << "%)" << endl;
        timer->Print("pc-stable step 1");
        cout << " (" << timer->time["pc-stable step 1"] / timer->time["pc-stable"] * 100 << "%)" << endl;
//        timer->Print("pc-stable step 2");
//        cout << " (" << timer->time["pc-stable step 2"] / timer->time["pc-stable"] * 100 << "%)" << endl;
//        timer->Print("pc-stable step 3");
//        cout << " (" << timer->time["pc-stable step 3"] / timer->time["pc-stable"] * 100 << "%)" << endl;
//
//        timer->Print("cg"); cout << " (" << timer->time["cg"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
//        timer->Print("ci"); cout << " (" << timer->time["ci"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
//
//        timer->Print("new & delete");
//        cout << " (" << timer->time["new & delete"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
//        timer->Print("config + count");
//        cout << " (" << timer->time["config + count"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
//        timer->Print("marginals");
//        cout << " (" << timer->time["marginals"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
//        timer->Print("g2 & df + p value");
//        cout << " (" << timer->time["g2 & df + p value"] / timer->time["pc-stable step 1"] * 100 << "%)" << endl;
    }
    timer->Print("pc-stable");
}

void PCStable::StructLearnByPCStable(Dataset *dts, int num_threads, int group_size, bool dag,
                                     Timer *timer, int verbose) {
    fastpgm::detail::ValidatePCStableParameters(group_size, num_threads);
    DiscardPendingEdgeChecks();
    num_ci_test = 0;
    sepset.clear();
    ValidateMarginalTableSizes(dts, network->num_nodes);

    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n'
             << "Generating undirected complete graph..." << endl;
    }

    timer->Start("pc-stable step 0");
    network->GenerateUndirectedCompleteGraph();
    /**
     * it takes quite a long time for the original implementation
     */
//    for (int i = 0; i < network->num_nodes; ++i) {
//        for (int j = i + 1; j < network->num_nodes; ++j) {
//            network->AddUndirectedEdge(i, j);
//        }
//    }
    timer->Stop("pc-stable step 0");

    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n'
             << "Removing edges level by level..." << endl << "Level 0... " << endl;
    }

    timer->Start("pc-stable step 1");

    /**
     * you can simply ignore this part as this part is not used in the current implementation.
     * key is node index, value is a map, contains the set of neighbor node indexes of the node and their weights. the
     * weight refers to the strength of association between the node and its neighbor, which is in fact the p-value
     * obtained from the level 0 of PC alg. step 1, smaller weight means stronger association. however, the strength is
     * not used in the current implementation.
     */
    map<int, map<int, double>> adjacencies;
    for (int i = 0; i < network->num_nodes; ++i) { // find neighbor set of each node i
        map<int, double> adjacency;
        for (int j = 0; j < network->num_nodes; ++j) { // all nodes except for i itself are neighbors of i
            if (i == j)
                continue;
            adjacency.insert(make_pair(j, 1.0));
        }
        adjacencies.insert(make_pair(i, adjacency));
    }

    /**
     * handles level (depth) 0. since the conditioning set is an empty set, only one CI test is required for each edge,
     * which is a marginal independence test. thus, we don't need the CI-level parallelism in level (depth) 0.
     */
    const int marginal_edge_count = network->num_edges;
#pragma omp parallel for num_threads(num_threads)
    for (int i = 0; i < marginal_edge_count; ++i) {
        int node_idx1 = network->vec_edges[i].GetNode1()->GetNodeIndex();
        int node_idx2 = network->vec_edges[i].GetNode2()->GetNodeIndex();

        if (verbose > 1) {
            cout << "--------------------------------------------------" << endl
                 << "* investigating " << network->FindNodePtrByIndex(node_idx1)->node_name
                 << " -- " << network->FindNodePtrByIndex(node_idx2)->node_name
                 << ", conditioning sets of size 0." << endl;
        }

        IndependenceTest *ci_test = new IndependenceTest(dts, alpha);
        IndependenceTest::Result result = ci_test->IndependenceResult(node_idx1, node_idx2, vector<int>(),
                                                                      "g square", timer);
        SAFE_DELETE(ci_test);
        bool independent = result.is_independent;
        if (verbose > 1) {
            cout << "    > node " << network->FindNodePtrByIndex(node_idx1)->node_name << " is ";
            if (independent) {
                cout << "independent";
            } else {
                cout << "dependent";
            }
            cout << " on " << network->FindNodePtrByIndex(node_idx2)->node_name;
            cout << " (p-value: " << result.p_value << ")." << endl;
        }

        if (!independent) { // the edge remains
            //-------------------------------- heuristic ---------------------------------//
            // store the p value - smaller means a stronger association
//            adjacencies[node_idx1][node_idx2] = result.p_value;
//            adjacencies[node_idx2][node_idx1] = result.p_value;
            //-------------------------------- heuristic ---------------------------------//
        } else {
            network->vec_edges[i].need_remove = true;
        }
    }
    AddCiTests(marginal_edge_count);

    for (int i = 0; i < network->num_edges; ++i) {
        int node_idx1 = network->vec_edges[i].GetNode1()->GetNodeIndex();
        int node_idx2 = network->vec_edges[i].GetNode2()->GetNodeIndex();

        if (network->vec_edges[i].need_remove) {
            sepset.emplace(std::minmax(node_idx1, node_idx2), set<int>{});
            // the edge node1 -- node2 should be removed
            // 1. delete the edge
            // note that using "DeleteUndirectedEdge(node_idx1, node_idx2)" will cause some (slight) extra computations
            network->vec_edges.erase(network->vec_edges.begin() + i);
            --network->num_edges;
            // 2. remove each other from adjacency set
            adjacencies[node_idx1].erase(node_idx2);
            adjacencies[node_idx2].erase(node_idx1);
            i--;
        }
    }

    if (verbose > 1) {
        cout << "* remaining edges:" << endl;
        network->PrintEdges();
    }

    double tmp = omp_get_wtime();
    if (verbose > 0) {
        cout << "# of CI-tests is " << num_ci_test << endl;
        cout << "# remaining edges = " << network->num_edges
             << ", time = " << tmp - timer->start_time["pc-stable step 1"] << endl;
    }

    for (int d = 1; d < depth; ++d) {
        if (verbose > 0) {
            cout << "Level " << d << "... " << endl;
        }

        bool more = SearchAtDepth(dts, d, num_threads, adjacencies, timer, group_size, verbose);

        if (verbose > 1) {
            cout << "* remaining edges:" << endl;
            network->PrintEdges();
        }

        double tmp = omp_get_wtime();
        if (verbose > 0) {
            cout << "# of CI-tests is " << num_ci_test << endl;
            cout << "# remaining edges = " << network->num_edges
                 << ", time = " << tmp - timer->start_time["pc-stable step 1"] << endl;
        }

        if (!more) {
            break;
        }
    }
    timer->Stop("pc-stable step 1");

    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n'
             << "Orienting v-structure" << endl;
    }

//    timer->Start("pc-stable step 2");
    OrientVStructure(adjacencies);
//    timer->Stop("pc-stable step 2");


    if (verbose > 0) {
        cout << "--------------------------------------------------" << '\n'
             << "Orienting other undirected edges" << endl;
    }

//    timer->Start("pc-stable step 3");
    OrientImplied(adjacencies);
//    timer->Stop("pc-stable step 3");

    if (dag) {
        DirectLeftEdges(adjacencies);
    }
}

/**
 * @brief: search for each level (c_depth, c_depth > 0) except for level 0
 * use a stack "stack_edge_id" to store all edges in this level
 * each time we pop "num_threads" edges (or less for the last times) and handle them (in parallel)
 * according to the results, some of the edges will push back again and some will not
 * repeat this process until the stack is empty, which means all edges in this level have been finished
 */
bool PCStable::SearchAtDepth(Dataset *dts, int c_depth, int num_threads, map<int, map<int, double>> &adjacencies,
                             Timer *timer, int group_size, int verbose) {
    fastpgm::detail::ValidatePCStableParameters(group_size, num_threads);
    fastpgm::detail::ValidatePCStableDepth(c_depth);
    DiscardPendingEdgeChecks();

    /**
     * the copied adjacency sets of all nodes are used and kept unchanged at each particular level c_depth
     * consequently, an edge deletion at one level does not affect the conditioning sets of the other nodes
     * and thus the output is independent with the variable ordering, called PC-stable
     */
    map<int, map<int, double>> adjacencies_copy = adjacencies;

    // push all edges into stack
    stack<int> stack_edge_id;
    for (int i = network->num_edges - 1; i >= 0; --i) {
        auto &edge = network->vec_edges[i];
        if (edge.cg != nullptr) {
            throw std::logic_error("PC-stable: detach borrowed generators before searching a layer.");
        }
        edge.process = NO;
        stack_edge_id.push(i);
    }

    int processing_edge_id[128];
    bool need_to_push[128];
    // A finished edge still contributes the tests from its last batch.
    int tests_by_slot[128];
    const auto collect_round = [&](int size) {
        try {
            std::uint64_t round_tests = 0;
            int size_error = 0;
            for (int i = size - 1; i >= 0; --i) {
                if (tests_by_slot[i] < 0) {
                    size_error = tests_by_slot[i];
                    continue;
                }
                round_tests += tests_by_slot[i];
                if (need_to_push[i]) {
                    stack_edge_id.push(processing_edge_id[i]);
                }
            }
            AddCiTests(round_tests);
            CheckCITaskSize(size_error);
        } catch (...) {
            // All workers have joined, and every attached generator belongs to this layer.
            for (int i = 0; i < network->num_edges; ++i) {
                auto &edge = network->vec_edges[i];
                SAFE_DELETE(edge.cg);
                ClearEdgeSearchState(edge);
            }
            throw;
        }
    };
    while (stack_edge_id.size() >= 128) {
        // pop 128 edges at one time
        for (int i = 0; i < 128; ++i) {
            processing_edge_id[i] = stack_edge_id.top();
            stack_edge_id.pop();
        }

#pragma omp parallel for num_threads(num_threads)
        for (int i = 0; i < 128; ++i) {
            need_to_push[i] = CheckEdgeImpl(dts, adjacencies_copy, c_depth, processing_edge_id[i],
                                            timer, group_size, verbose, tests_by_slot[i]);
        }

        collect_round(128);
    }

    while (!stack_edge_id.empty()) { // have 1~127 left
        int size = stack_edge_id.size();
        for (int i = 0; i < size; ++i) {
            processing_edge_id[i] = stack_edge_id.top();
            stack_edge_id.pop();
        }

        int p = (size > num_threads) ? num_threads : size;
#pragma omp parallel for num_threads(p)
        for (int i = 0; i < size; ++i) {
            need_to_push[i] = CheckEdgeImpl(dts, adjacencies_copy, c_depth, processing_edge_id[i],
                                            timer, group_size, verbose, tests_by_slot[i]);
        }

        collect_round(size);
    }

    /**------------------- using task (with bugs), and the sequential while-loop version -------------------**/
//#pragma omp parallel num_threads(4)
//#pragma omp single
//    {
//        while (!stack_edge_id.empty()) {
//            // pop one edge
//            int processing_edge_id = stack_edge_id.top();
//            stack_edge_id.pop();
//            cout << omp_get_thread_num() << ": pop edge " << processing_edge_id << endl;
//
//#pragma omp task
//            {
//                cout << omp_get_thread_num() << ": begin testing edge " << processing_edge_id
//                     << ", process = " << network->vec_edges[processing_edge_id].process << endl;
//                // handle one edge
//                bool push = CheckEdge(dts, adjacencies_copy, c_depth, processing_edge_id, group_size, verbose);
//                cout << omp_get_thread_num() << ": end testing edge " << processing_edge_id << endl;
//
//                if (push) {
//                    // if this edge has not been finished, push back to the stack
//#pragma omp critical
//                    stack_edge_id.push(processing_edge_id);
//                    cout << omp_get_thread_num() << ": push edge " << processing_edge_id << endl;
//                }
//            }
//        }
//    }

//    while (!stack_edge_id.empty()) {
//        // pop one edge
//        int processing_edge_id = stack_edge_id.top();
//        stack_edge_id.pop();
//
//        // handle one edge
//        bool push = CheckEdge(dts, adjacencies_copy, c_depth, processing_edge_id, group_size, verbose);
//
//        if (push) {
//            // if this edge has not been finished, push back to the stack
//            stack_edge_id.push(processing_edge_id);
//        }
//    }
    /**------------------- using task (with bugs), and the sequential while-loop version -------------------**/

    for (int i = 0; i < network->num_edges; ++i) {
        int node_idx1 = network->vec_edges[i].GetNode1()->GetNodeIndex();
        int node_idx2 = network->vec_edges[i].GetNode2()->GetNodeIndex();

        if (network->vec_edges[i].need_remove) {
            const auto& separating_set = network->vec_edges[i].vec_adj;
            sepset.emplace(std::minmax(node_idx1, node_idx2),
                           set<int>(separating_set.begin(), separating_set.end()));
            // the edge x -- y should be removed
            // 1. delete the edge
            // note that using "DeleteUndirectedEdge(x->GetNodeIndex(), y->GetNodeIndex())"
            // will cause some (slight) extra computations
            network->vec_edges.erase(network->vec_edges.begin() + i);
            --network->num_edges;
            // 2. remove each other from adjacency set
            adjacencies[node_idx1].erase(node_idx2);
            adjacencies[node_idx2].erase(node_idx1);
            i--;
        }
    }
    return (FreeDegree(adjacencies) > c_depth);
}

/**
 * handle one edge
 * the core is to first construct a "cg" for this edge if necessary,
 *                then call the function to handle a group of ci tests for this edge
 * according to the results, determine whether the edge needs to be removed
 *                                             the edge has been finished handling
 *                                             the edge needs to be pushed back to the stack
 * @return whether the edge need to be pushed or not
 */
bool PCStable::CheckEdge(Dataset *dts, const map<int, map<int, double>> &adjacencies, int c_depth,
                         int edge_id, Timer *timer, int group_size, int verbose) {
    fastpgm::detail::ValidatePCStableGroupSize(group_size);
    fastpgm::detail::ValidatePCStableDepth(c_depth);

    auto &edge = network->vec_edges.at(edge_id);
    auto pending = pending_edge_checks.find(edge_id);
    if (pending == pending_edge_checks.end()) {
        if (edge.cg != nullptr || edge.process != NO) {
            throw std::logic_error("PC-stable: CheckEdge requires a fresh edge or a pending CheckEdge task.");
        }
    } else {
        if (edge.cg != pending->second.get()) {
            throw std::logic_error("PC-stable: the generator of a pending CheckEdge task has changed.");
        }
        // CheckEdgeImpl may delete the generator. Only the active call owns it until it returns.
        pending->second.release();
    }

    try {
        int tests_executed;
        const bool requeue = CheckEdgeImpl(dts, adjacencies, c_depth, edge_id, timer, group_size, verbose,
                                           tests_executed);
        CheckCITaskSize(tests_executed);
        AddCiTests(tests_executed);
        if (requeue) {
            if (pending == pending_edge_checks.end()) {
                pending = pending_edge_checks.emplace(edge_id, nullptr).first;
            }
            pending->second.reset(edge.cg);
        } else if (pending != pending_edge_checks.end()) {
            pending_edge_checks.erase(pending);
        }
        return requeue;
    } catch (...) {
        SAFE_DELETE(edge.cg);
        ClearEdgeSearchState(edge);
        if (pending != pending_edge_checks.end()) {
            pending_edge_checks.erase(pending);
        }
        throw;
    }
}

bool PCStable::CheckEdgeImpl(Dataset *dts, const map<int, map<int, double>> &adjacencies, int c_depth,
                             int edge_id, Timer *timer, int group_size, int verbose, int &tests_executed) {
    int x_idx = network->vec_edges[edge_id].GetNode1()->GetNodeIndex();
    int y_idx = network->vec_edges[edge_id].GetNode2()->GetNodeIndex();

    if (verbose > 1) {
        cout << "--------------------------------------------------" << endl
             << "* investigating " << network->vec_edges[edge_id].GetNode1()->node_name << " -- "
             << network->vec_edges[edge_id].GetNode2()->node_name << ", conditioning sets of size "
             << c_depth << "." << endl;
    }

//    timer->Start("cg");
    if (network->vec_edges[edge_id].process == NO) {
        /**
         * case 1: this edge have not been processed
         * a. get the neighbors of node1 and store them in "vec_adj"
         * b. construct cg to get ready for choice generation, set "process" = NODE1
         *   c. if the number of neighbors of node1 is less than c_depth, do a and b for node2
         *     d. if the number of neighbors of node2 is less than c_depth:
         *          no need to push, no need to remove, process = NO
         */
        // get the neighbors of node x
        int num_adj = FindAdjacencies(adjacencies, edge_id, x_idx, y_idx);

        // prepare to generate choice and set "process" = NODE1
        if (num_adj >= c_depth) {
            network->vec_edges[edge_id].cg = new ChoiceGenerator(num_adj, c_depth);
            network->vec_edges[edge_id].process = NODE1;
        } else {
            // get the neighbors of node y
            int num_adj = FindAdjacencies(adjacencies, edge_id, y_idx, x_idx);

            // prepare to generate choice and set "process" = NODE2
            if (num_adj >= c_depth) {
                network->vec_edges[edge_id].cg = new ChoiceGenerator(num_adj, c_depth);
                network->vec_edges[edge_id].process = NODE2;
            } else {
                network->vec_edges[edge_id].need_remove = false;
                tests_executed = 0;
                return false;
            }
        }
    } else if (network->vec_edges[edge_id].process == ENODE1) {
        /**
         * case 2: this edge has finished processing node1
         * a. get the neighbors of node2 and store them in "vec_adj"
         * b. construct cg to get ready for choice generation, set "process" = NODE2
         *   c. if the number of neighbors of node2 is less than c_depth:
         *          no need to push, no need to remove, process = NO
         */
        // get the neighbors of node y
        int num_adj = FindAdjacencies(adjacencies, edge_id, y_idx, x_idx);

        // prepare to generate choice and set "process" = NODE2
        if (num_adj >= c_depth) {
            network->vec_edges[edge_id].cg = new ChoiceGenerator(num_adj, c_depth);
            network->vec_edges[edge_id].process = NODE2;
        } else {
            network->vec_edges[edge_id].need_remove = false;
            tests_executed = 0;
            return false;
        }
    }
//    timer->Stop("cg");

//    timer->Start("ci");
    /**
     * do the next "group_size" ci tests
     * if independent: delete "cg", need remove, no need to push
     * if dependent:
     *      if finish = false: need to push
     *      if finish = true, process = NODE1: delete "cg", need to push, process = ENODE1
     *      if finish = true, process = NODE2: delete "cg", no need remove, no need to push, process = NO
     */
    bool ind = TestingImpl(dts, c_depth, edge_id, x_idx, y_idx, timer, group_size, verbose, tests_executed);
//    timer->Stop("ci");

    if (tests_executed < 0) {
        return false;
    }
    if (ind) {
        SAFE_DELETE(network->vec_edges[edge_id].cg);
        network->vec_edges[edge_id].need_remove = true;
        return false;
    } else {
        if (!network->vec_edges[edge_id].finish) {
            return true;
        } else {
            if (network->vec_edges[edge_id].process == NODE1) {
                SAFE_DELETE(network->vec_edges[edge_id].cg);
                network->vec_edges[edge_id].process = ENODE1;
                return true;
            } else {
                SAFE_DELETE(network->vec_edges[edge_id].cg);
                network->vec_edges[edge_id].need_remove  = false;
                return false;
            }
        }
    }
}

/**
 * find the adjacent nodes of node "x_idx" except for node "y_idx"
 * store them in its "vec_adj" and return the number of its adjacent nodes
 */
int PCStable::FindAdjacencies(const map<int, map<int, double>> &adjacencies, int edge_id, int x_idx, int y_idx) {
    // get the neighbors of node x
    set<int> set_adjx;
    for (auto it = adjacencies.at(x_idx).begin(); it != adjacencies.at(x_idx).end(); ++it) {
        set_adjx.insert((*it).first);
    }
    set_adjx.erase(y_idx);

    // copy to a vector to access by position, which will be used for choice generating
    network->vec_edges[edge_id].vec_adj.clear();
    network->vec_edges[edge_id].vec_adj.reserve(set_adjx.size());
    for (const auto &adjx : set_adjx) {
        network->vec_edges[edge_id].vec_adj.push_back(adjx);
    }
    return set_adjx.size();
}

/**
 * @brief: check whether a subset Z of adjacency of x can be found,
 *         such that x _||_ y | Z, and the size of Z is "c_depth"
 *         if such a Z can be found, store it in the edge's vec_adj for the removal pass
 * heuristic: perform a set of the most promising tests for each edge
 *            candidate variables of Z are that have a stronger association with X and Y
 *            lower p-value indicates stronger dependence and stronger association between the variables
 * @return true if such a Z can be found, which means edge x -- y should be deleted
 */
bool PCStable::Testing(Dataset *dts, int c_depth, int edge_idx, int x_idx, int y_idx,
                       Timer *timer, int group_size, int verbose) {
    fastpgm::detail::ValidatePCStableGroupSize(group_size);
    fastpgm::detail::ValidatePCStableDepth(c_depth);

    int tests_executed;
    const bool independent = TestingImpl(dts, c_depth, edge_idx, x_idx, y_idx, timer, group_size,
                                         verbose, tests_executed);
    CheckCITaskSize(tests_executed);
    AddCiTests(tests_executed);
    return independent;
}

bool PCStable::TestingImpl(Dataset *dts, int c_depth, int edge_idx, int x_idx, int y_idx,
                           Timer *timer, int group_size, int verbose, int &tests_executed) {
//    cout << omp_get_thread_num() << ": current choice: ";
//    if (!network->vec_edges[edge_idx].cg.choice.empty()) {
//        for (int i = 0; i < c_depth; ++i) {
//            cout << network->vec_edges[edge_idx].cg.choice[i] << " ";
//        }
//        cout << endl;
//    } else {
//        cout << "no " << endl;
//    }

    // fetch multiple ci tests at one time
    vector<vector<int>> choices = network->vec_edges[edge_idx].cg->NextN(group_size);

    if (!choices.front().empty()) {
        int valid_sets = group_size;
        if (choices.back().empty()) {
            // NextN() appends empty vectors only after the last valid set.
            const auto first_empty = std::partition_point(choices.begin(), choices.end(),
                                                         [](const vector<int> &choice) { return !choice.empty(); });
            valid_sets = static_cast<int>(first_empty - choices.begin());
        }

        vector<int> Z;
        const auto elements = fastpgm::detail::FlattenedConditioningElements(valid_sets, c_depth);
        if (!fastpgm::detail::FitsFlattenedConditioningBatch(elements, Z.max_size())) {
            tests_executed = kConditioningBatchTooLarge;
            return false;
        }
        Z.reserve(static_cast<vector<int>::size_type>(elements));
        for (int i = 0; i < valid_sets; ++i) {
            for (int j = 0; j < c_depth; ++j) {
                Z.push_back(network->vec_edges[edge_idx].vec_adj[choices[i][j]]);
            }
        }

        IndependenceTest ci_test(dts, alpha);
        IndependenceTest::Result result(0.0, false);
        try {
            result = ci_test.IndependenceResult(x_idx, y_idx, Z, "g square", timer, valid_sets);
        } catch (const fastpgm::detail::CellTableSizeError &) {
            tests_executed = kCellTableTooLarge;
            return false;
        }
        tests_executed = valid_sets;
        bool independent = result.is_independent;

        if (independent) {
            int first_id = result.first; // get the first independent one

            // This edge will not be queued again, so reuse its candidate buffer.
            auto& separating_set = network->vec_edges[edge_idx].vec_adj;
            const auto offset = static_cast<vector<int>::difference_type>(
                    fastpgm::detail::FlattenedConditioningElements(first_id, c_depth));
            std::copy_n(Z.begin() + offset, c_depth, separating_set.begin());
            separating_set.resize(c_depth);

            if (verbose > 1) {
                cout << "    **** finish this group: ";
                cout << "node " << network->FindNodePtrByIndex(x_idx)->node_name << " is independent";
                cout << " on " << network->FindNodePtrByIndex(y_idx)->node_name << " given ";
                for (const auto &z_idx : separating_set) {
                    cout << network->FindNodePtrByIndex(z_idx)->node_name << " ";
                }
                cout << "(group id = " << first_id << ")." << endl;
            }
            return true;
        }

        // dependent
        if (verbose > 1) {
            cout << "    **** finish this group: ";
            cout << "node " << network->FindNodePtrByIndex(x_idx)->node_name << " is dependent";
            cout << " on " << network->FindNodePtrByIndex(y_idx)->node_name << " in this group." << endl;
        }

        if (valid_sets == group_size) {
            network->vec_edges[edge_idx].finish = false;
        } else {
            network->vec_edges[edge_idx].finish = true;
        }
        return false;
    }

    tests_executed = 0;
    network->vec_edges[edge_idx].finish = true;
    return false;
}

/**
 * @return the max |adj(X)\{Y}| for all pairs of nodes (X,Y)
 * I think it is just equal to the max |adj(X)| - 1 for all nodes X
 */
int PCStable::FreeDegree(const map<int, map<int, double>> &adjacencies) {
    int max = 0;
    for (int i = 0; i < network->num_nodes; ++i) {
        max = (adjacencies.at(i).size() > max) ? adjacencies.at(i).size() : max;
    }
    return (max - 1);
}

namespace {

// Proposed arrows enter child. Ignore its outgoing arcs that the collider would reverse.
bool ReachesProposedParent(const Network &network, const Node &child, int parent1, int parent2 = -1) {
    if (child.set_children_indexes.empty()) {
        return false;
    }
    vector<bool> visited(network.num_nodes, false);
    vector<int> pending;
    visited[child.GetNodeIndex()] = true;
    for (int next : child.set_children_indexes) {
        if (next != parent1 && next != parent2) {
            pending.push_back(next);
            visited[next] = true;
        }
    }

    while (!pending.empty()) {
        const int node = pending.back();
        pending.pop_back();
        for (int next : network.FindNodePtrByIndex(node)->set_children_indexes) {
            if (next == parent1 || next == parent2) {
                return true;
            }
            if (!visited[next]) {
                pending.push_back(next);
                visited[next] = true;
            }
        }
    }
    return false;
}

void CommitDirection(Network &network, Edge &edge, Node *parent, Node *child) {
    network.SetParentChild(parent, child);
    edge = Edge(parent, child, TAIL, ARROW);
}

bool TryOrientUndirectedEdge(Network &network, Edge &edge, int parent_idx) {
    Node *parent = edge.node1;
    Node *child = edge.node2;
    if (parent->GetNodeIndex() != parent_idx) {
        std::swap(parent, child);
    }
    if (ReachesProposedParent(network, *child, parent_idx)) {
        return false;
    }
    CommitDirection(network, edge, parent, child);
    return true;
}

void GroupUndirectedEdgesFirst(vector<Edge> &edges) {
    // Some graph consumers use the first edge to distinguish a DAG from a partially directed graph.
    std::stable_partition(edges.begin(), edges.end(), [](const Edge &edge) {
        return edge.end_point1 == TAIL && edge.end_point2 == TAIL;
    });
}

} // namespace

/**
 * @brief: set all direction of the edges that are part of a v-structure
 * for each triplet a -- b -- c, if
 *      1) a is not adjacent to c
 *      2) b is not in the sepset of (a, c)
 * replace it with the v-structure a -> b <- c
 *
 * note that for PC-stable, the skeleton is estimated order-independently but not the v-structures!
 * A later collider can reverse earlier orientations if both of its arrows can be committed without a cycle.
 */
void PCStable::OrientVStructure(const map<int, map<int, double>> &adjacencies) {
    map<pair<int, int>, Edge*> edges_by_pair;
    bool oriented = false;
    for (int b = 0; b < network->num_nodes; ++b) { // for all nodes in the graph
        vector<int> vec_adjacent_nodes;
        for (const auto &adj_w : adjacencies.at(b)) {
            vec_adjacent_nodes.push_back(adj_w.first);
        }

        if (adjacencies.at(b).size() < 2) {
            continue;
        }
        ChoiceGenerator cg(adjacencies.at(b).size(), 2); // find two adjacent nodes of this node
        vector<int> combination;

        while (!(combination = cg.Next()).empty()) {
            int a = vec_adjacent_nodes[combination[0]];
            int c = vec_adjacent_nodes[combination[1]];

            // 1) a is not adjacent to c; skip if a is adjacent to c
            if (network->IsAdjacentTo(adjacencies, a, c)) {
                continue;
            }
            // 2) b is not in the sepset of (a, c)
            const auto key = std::minmax(a, c);
            const auto found = sepset.find(key);
            if (found == sepset.end()) {
                throw std::logic_error("PC-stable internal error: missing separating set for nodes (" +
                                       std::to_string(key.first) + ", " + std::to_string(key.second) + ").");
            }
            const auto& separating_set = found->second;
            if (separating_set.count(b) || (network->IsDirectedFromTo(a, b) && network->IsDirectedFromTo(c, b))) {
                continue;
            }

            Node *child = network->FindNodePtrByIndex(b);
            // Check both arrows before changing either edge or the node metadata.
            if (ReachesProposedParent(*network, *child, a, c)) {
                continue;
            }
            if (edges_by_pair.empty()) {
                // Edge addresses remain stable until this orientation phase has finished.
                for (auto &edge : network->vec_edges) {
                    const int left = edge.node1->GetNodeIndex();
                    const int right = edge.node2->GetNodeIndex();
                    edges_by_pair.emplace(std::minmax(left, right), &edge);
                }
            }
            Edge &ab = *edges_by_pair.at(std::minmax(a, b));
            Edge &bc = *edges_by_pair.at(std::minmax(b, c));
            Node *left = network->FindNodePtrByIndex(a);
            Node *right = network->FindNodePtrByIndex(c);
            if (child->set_children_indexes.count(a)) {
                network->RemoveParentChild(child, left);
            }
            if (child->set_children_indexes.count(c)) {
                network->RemoveParentChild(child, right);
            }
            if (!child->set_parent_indexes.count(a)) {
                CommitDirection(*network, ab, left, child);
            }
            if (!child->set_parent_indexes.count(c)) {
                CommitDirection(*network, bc, right, child);
            }
            oriented = true;
        }
    }
    if (oriented) {
        GroupUndirectedEdgesFirst(network->vec_edges);
    }
}

/**
 * @brief: orient remaining undirected edge as many as possible according to 3 rules
 *      1) if a->b, b--c, and a is not adj to c, then b->c (to avoid v-structures)
 *      2) if a->b->c, a--c, then a->c (to avoid circles)
 *      3) if d--a, d--b, d--c, b->a, c->a, b and c are not adjacent, then orient d->a
 *
 * note that for PC-stable, the skeleton is estimated order-independently but not the edge orientations!
 */
void PCStable::OrientImplied(const map<int, map<int, double>> &adjacencies) {
    bool any_oriented = false;
    bool oriented;
    do {
        oriented = false;
        // Commit in place while iterating, and move the directed edges out only after the rules reach a fixed point.
        for (auto &edge : network->vec_edges) {
            if (edge.IsDirected()) {
                continue;
            }
            const int x = edge.node1->GetNodeIndex();
            const int y = edge.node2->GetNodeIndex();
            if ((MatchesRule1(adjacencies, x, y) && TryOrientUndirectedEdge(*network, edge, x)) ||
                (MatchesRule1(adjacencies, y, x) && TryOrientUndirectedEdge(*network, edge, y)) ||
                (MatchesRule2(adjacencies, x, y) && TryOrientUndirectedEdge(*network, edge, x)) ||
                (MatchesRule2(adjacencies, y, x) && TryOrientUndirectedEdge(*network, edge, y)) ||
                (MatchesRule3(adjacencies, x, y) && TryOrientUndirectedEdge(*network, edge, x)) ||
                (MatchesRule3(adjacencies, y, x) && TryOrientUndirectedEdge(*network, edge, y))) {
                oriented = true;
            }
        }
        any_oriented |= oriented;
    } while (oriented);
    if (any_oriented) {
        GroupUndirectedEdgesFirst(network->vec_edges);
    }
}

bool PCStable::OrientUndirectedEdge(int parent, int child) {
    auto &edges = network->vec_edges;
    const int pos = network->GetUndirectedEdge(network->FindNodePtrByIndex(parent),
                                               network->FindNodePtrByIndex(child));
    if (pos < 0 || !TryOrientUndirectedEdge(*network, edges[pos], parent)) {
        return false;
    }
    std::rotate(edges.begin() + pos, edges.begin() + pos + 1, edges.end());
    return true;
}

/**
 * orientation rule1: if a->b, b--c, and a is not adj to c, then b->c (to avoid v-structures)
 */
bool PCStable::Rule1(const map<int, map<int, double>> &adjacencies, int b_idx, int c_idx) {
    return MatchesRule1(adjacencies, b_idx, c_idx) && OrientUndirectedEdge(b_idx, c_idx);
}

bool PCStable::MatchesRule1(const map<int, map<int, double>> &adjacencies, int b_idx, int c_idx) {
    for (const auto &a_idx: network->GetParentIdxesOfNode(b_idx)) { // for every parent a of b
        if (!network->IsAdjacentTo(adjacencies, c_idx, a_idx)) {
            return true;
        }
    }
    return false;
}

/**
 * orientation rule2: if a->b->c, a--c, then a->c (to avoid circles)
 */
bool PCStable::Rule2(const map<int, map<int, double>> &adjacencies, int a_idx, int c_idx) {
    return MatchesRule2(adjacencies, a_idx, c_idx) && OrientUndirectedEdge(a_idx, c_idx);
}

bool PCStable::MatchesRule2(const map<int, map<int, double>> &adjacencies, int a_idx, int c_idx) {
    // get common neighbors of a and c
    vector<int> common_idx = GetCommonAdjacents(adjacencies, a_idx, c_idx);

    for (const int &b_idx : common_idx) { // check every common neighbor b of a and c
        if (network->IsDirectedFromTo(a_idx, b_idx) &&
            network->IsDirectedFromTo(b_idx, c_idx)) { // a->b && b->c
            return true;
        }
    }
    return false;
}

/**
 * orientation rule3: if d--a, d--b, d--c, b->a, c->a, b and c are not adjacent, then orient d->a
 */
bool PCStable::Rule3(const map<int, map<int, double>> &adjacencies, int d_idx, int a_idx) {
    return MatchesRule3(adjacencies, d_idx, a_idx) && OrientUndirectedEdge(d_idx, a_idx);
}

namespace {

bool MatchesRule3Edges(Network &network, const map<int, map<int, double>> &adjacencies,
                       int a_idx, int d_idx, int b_idx, int c_idx) {
    return network.IsUndirected(adjacencies, d_idx, b_idx) &&
           network.IsUndirected(adjacencies, d_idx, c_idx) &&
           network.IsDirectedFromTo(b_idx, a_idx) &&
           network.IsDirectedFromTo(c_idx, a_idx);
}

} // namespace

bool PCStable::MatchesRule3(const map<int, map<int, double>> &adjacencies, int d_idx, int a_idx) {
    // get common neighbors of a and d
    vector<int> common_idx = GetCommonAdjacents(adjacencies, a_idx, d_idx);

    if (common_idx.size() < 2) {
        return false;
    }
    // a and d has more than or equal to 2 common adjacents
    for (int i = 0; i < common_idx.size(); ++i) {
        for (int j = i + 1; j < common_idx.size(); ++j) {
            // find two adjacents b and c, b and c are not adjacent
            int b_idx = common_idx[i];
            int c_idx = common_idx[j];
            if (!network->IsAdjacentTo(adjacencies, b_idx, c_idx) &&
                MatchesRule3Edges(*network, adjacencies, a_idx, d_idx, b_idx, c_idx)) {
                return true;
            }
        }
    }
    return false;
}

/**
 * @brief: R3Helper is to check the following 4 edges' direction:
 * d--b, d--c, b->a, c->a
 */
bool PCStable::R3Helper(const map<int, map<int, double>> &adjacencies, int a_idx, int d_idx, int b_idx, int c_idx) {
    return MatchesRule3Edges(*network, adjacencies, a_idx, d_idx, b_idx, c_idx) &&
           OrientUndirectedEdge(d_idx, a_idx);
}
