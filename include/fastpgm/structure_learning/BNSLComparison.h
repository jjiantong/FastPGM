//
// Created by jjt on 2021/7/10.
//

#ifndef BAYESIANNETWORK_BNSLCOMPARISON_H
#define BAYESIANNETWORK_BNSLCOMPARISON_H

#include <stdexcept>

#include "fastpgm/Network.h"

namespace fastpgm {

class SHDVariableError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

} // namespace fastpgm

/**
 * this class is used to measure the quality of the learned Bayesian Networks
 * available metrics include
 *      Structural Hamming Distance (SHD)
 */
class BNSLComparison {
public:
    enum class Mode { CPDAG, DAG };

    Network* true_graph;
    Network* learned_graph;

    BNSLComparison(Network* true_graph, Network* learned_graph);
    // The training columns identify the real learned nodes by index, before adding any synthetic nodes.
    BNSLComparison(Network* true_graph, Network* learned_graph, const vector<string>& training_variables);

    int GetSHD();
    int GetSHD(Mode mode);
    int GetSHDOneEdge(int index1, int index2);

private:
    vector<int> reference_indexes;
    bool align_by_name = false;

    int ComparePair(const vector<Edge>& reference_edges, int index1, int index2);
};


#endif //BAYESIANNETWORK_BNSLCOMPARISON_H
