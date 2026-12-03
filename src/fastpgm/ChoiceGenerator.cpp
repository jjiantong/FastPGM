//
// Created by jjt on 2021/6/26.
//

#include "fastpgm/ChoiceGenerator.h"

#include <stdexcept>
#include <string>

ChoiceGenerator::ChoiceGenerator(int a, int b) {
    if (b < 1 || b > a) {
        throw std::invalid_argument("ChoiceGenerator: expected 1 <= b <= a (got a = " +
                                    std::to_string(a) + ", b = " + std::to_string(b) + ").");
    }

    this->a = a;
    this->b = b;
    diff = a - b;

    /**
     * initialize the choice array with successive b int [0 1 2 ...]
     * set the value at the last index one less than it would be ([0 1 2 ... b-2 b-2])
     * so that on the first call to next() correctly returns the first combination ([0 1 2 ... b-1])
     */
    choice.reserve(b);
    for (int i = 0; i < b - 1; i++) {
        choice.push_back(i);
    }
    choice.push_back(b-2);
}

vector<vector<int>> ChoiceGenerator::NextN(int n) {
    if (n < 0) {
        throw std::invalid_argument("ChoiceGenerator::NextN: n must be non-negative (got " +
                                    std::to_string(n) + ").");
    }

    vector<vector<int>> choices;
    choices.reserve(n);

    for (int i = 0; i < n; ++i) {
        vector<int> c = Next();
        choices.push_back(c);
    }
    return choices;
}

vector<int> ChoiceGenerator::Next() {
    //-------------------- multiple ci tests at one time -------------------//
    if (choice.empty()) {
        return vector<int>();
    }
    //-------------------- multiple ci tests at one time -------------------//
    int i = b;

    // Scan from the right, find the first index whose value is less than its expected maximum (i + diff),
    // and then perform the fill() operation at this index, because this index is able to be added
    while (--i > -1) {
        if (choice[i] < i + diff) {
            Fill(i);
            return choice;
        }
    }
    return vector<int>();
}

/**
 * fill the 'choice' array, from index 'index' to the end of the array,
 * with successive integers starting with choice[index] + 1
 * @param index the index to begin this incrementing operation
 */
void ChoiceGenerator::Fill(int index) {
    choice[index]++;

    for (int i = index + 1; i < b; ++i) {
        choice[i] = choice[i - 1] + 1;
    }
}
