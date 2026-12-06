//
// Created by jjt on 2021/6/23.
//

#ifndef BAYESIANNETWORK_EDGE_H
#define BAYESIANNETWORK_EDGE_H

#include "Node.h"
#include "ChoiceGenerator.h"

enum EndPoint {ARROW, TAIL};
enum Label {COMPELLED, REVERSIBLE};
enum Process {NO, NODE1, ENODE1, NODE2};

class Edge {
public:
    Node* node1 = nullptr;
    Node* node2 = nullptr;
    EndPoint end_point1 = TAIL;
    EndPoint end_point2 = TAIL;
    bool need_remove = false;

    Process process = NO;
    ChoiceGenerator *cg = nullptr; // Non-owning; the search or an external caller manages the generator.
    vector<int> vec_adj; // Candidate neighbors, or the separating set once a positive-depth search succeeds.
    bool finish = false;
    /**
     * are used for converting DAG to CPDAG
     * an edge e is labeled as COMPELLED means e is in every graph of the equivalence class
     * otherwise it is labeled as REVERSIBLE and it can be converted to undirected edge
     */
    bool is_ordered = false;
    Label label = REVERSIBLE; // The CPDAG algorithm tracks unclassified edges separately.

    Edge(){}
    Edge(Node* node1, Node* node2, EndPoint end_point1, EndPoint end_point2); // for directed edges
    Edge(Node* node1, Node* node2); // for undirected edges

    // define the "==" operator to compare two Edge object.
    bool operator == (const Edge edge) const {
        return (this->node1 == edge.node1) &&
               (this->node2 == edge.node2) &&
               (this->end_point1 == edge.end_point1) &&
               (this->end_point2 == edge.end_point2);
    }

    Node* GetNode1();
    Node* GetNode2();
    EndPoint GetEndPoint1();
    EndPoint GetEndPoint2();
    bool IsDirected();
};





#endif //BAYESIANNETWORK_EDGE_H
