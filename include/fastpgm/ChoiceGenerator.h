//
// Created by jjt on 2021/6/26.
//

#ifndef BAYESIANNETWORK_CHOICEGENERATOR_H
#define BAYESIANNETWORK_CHOICEGENERATOR_H

#include <iostream>
#include <vector>

using namespace std;

/**
 * Generates all combinations of b indices from [0, a) in lexicographic order.
 * Each combination contains b indices in strictly increasing order.
 */
class ChoiceGenerator {
public:

    int a; // number of objects being selected from
    int b; // number of objects in the desired selection
    int diff; // difference between a and b (should be non-negative)
    vector<int> choice; // internally stored choice

    // Requires 1 <= b <= a. Throws std::invalid_argument otherwise.
    ChoiceGenerator(int a, int b);

    // Returns exactly n entries, with empty vectors for entries after exhaustion.
    // A zero-size batch leaves the enumeration unchanged. Throws std::invalid_argument for n < 0.
    vector<vector<int>> NextN(int n);
    // Returns the next combination, or an empty vector if the sequence is exhausted.
    vector<int> Next();
    void Fill(int index);
};

#endif //BAYESIANNETWORK_CHOICEGENERATOR_H
