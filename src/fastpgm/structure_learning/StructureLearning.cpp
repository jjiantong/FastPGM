//
// Created by jjt on 2021/6/17.
//

#include "fastpgm/structure_learning/StructureLearning.h"

#include <memory>

/**
 * @brief: add each node in the network, contains:
 * index, name, domain size, possible values
 */
void StructureLearning::AssignNodeInformation(Dataset *dts) {
    network->num_nodes = dts->num_vars;

    // Assign an index for each node.
    for (int i = 0; i < network->num_nodes; ++i) {
        // construct a node in the network
        auto node_ptr = std::make_unique<DiscreteNode>(i);

        // give this node a name, mainly for print
        if (dts->vec_var_names.size() == network->num_nodes) {
            node_ptr->node_name = dts->vec_var_names[i];
        } else {
            node_ptr->node_name = to_string(i);//use id as name
        }

        // copy `vars_possible_values`_ids from dts
        node_ptr->possible_values_ids = dts->vars_possible_values_ids[i];

        //set the potential values for this node
        int domain_size = dts->num_of_possible_values_of_disc_vars[i];
        node_ptr->SetDomainSize(domain_size);
        network->map_idx_node_ptr[i] = node_ptr.get();
        node_ptr.release();
    }
}

/**
 * @brief: assign an order of the nodes; the order will be used in structure learning
 */
vector<int> StructureLearning::AssignNodeOrder(string topo_ord_constraint) {

    vector<int> ord;
    ord.reserve(network->num_nodes);
    for (int i = 0; i < network->num_nodes; ++i) {
        ord.push_back(i);   // the nodes are created the same order as in the dataset.
    }

    cout << "topo_ord_constraint: " << topo_ord_constraint << endl;
    //choose an order to serve as a constraint during learning
    if (topo_ord_constraint == "dataset-ord") {
        // Do nothing.
    }
    else if (topo_ord_constraint == "random") {
        std::srand(unsigned(std::time(0)));
        std::random_shuffle(ord.begin(), ord.end());
    }
    else if (topo_ord_constraint == "best") {
        ord = vector<int> {};//no order is provided (i.e. no constraint)
    }
    else {
        fprintf(stderr, "Error in function [%s]!\nInvalid topological ordering restriction!", __FUNCTION__);
        exit(1);
    }

    return ord;
}

/**
 * @brief: direct the edge (direction: from a to c)
 *      1, delete undirected edge a--c
 *      2, add directed edge a->c
 * It is ensured that a--c exists.
 */
bool StructureLearning::Direct(int a, int c) {
    // Instead of deleting undirected edge -> adding directed edge and checking loop
    // -> if loop exists, deleting undirected edge, we can just adding directed edge
    // and checking loop -> if loop doesn't exist, deleting undirected edge. This is
    // because checking circle doesn't need `vec_edges` and deleting undirected edge
    // only affects `vec_edges`.
    bool added = network->AddDirectedEdge(a, c);
    if (added) {
        network->DeleteUndirectedEdge(a, c);
    }
    return added;
}

/**
 * @brief: find common neighbors of x and y
 * @param x_idx index of node x
 * @param y_idx index of node y
 * @return common neighbor set
 */
vector<int> StructureLearning::GetCommonAdjacents(const map<int, map<int, double>> &adjacencies, int x_idx, int y_idx) {
    set<int> adjacent_x, adjacent_y, set_common_idx;
    for (auto it = adjacencies.at(x_idx).begin(); it != adjacencies.at(x_idx).end(); ++it) {
        adjacent_x.insert((*it).first);
    }
    for (auto it = adjacencies.at(y_idx).begin(); it != adjacencies.at(y_idx).end(); ++it) {
        adjacent_y.insert((*it).first);
    }
    set_intersection(adjacent_x.begin(), adjacent_x.end(),
                     adjacent_y.begin(), adjacent_y.end(),
                     inserter(set_common_idx, set_common_idx.begin()));
    vector<int> common_idx(set_common_idx.begin(), set_common_idx.end());
    return common_idx;
}

/**
 * Extend the partially directed graph using Dor–Tarsi sink elimination.
 */
void StructureLearning::DirectLeftEdges(const map<int, map<int, double>> &adjacencies) {
    struct IncidentEdge {
        Node *neighbor;
        Edge *edge;
    };
    struct PlannedDirection {
        Node *parent;
        Node *sink;
        Edge *edge;
    };

    vector<vector<IncidentEdge>> undirected(network->num_nodes);
    for (auto &edge : network->vec_edges) {
        if (!edge.IsDirected()) {
            undirected[edge.node1->GetNodeIndex()].push_back({edge.node2, &edge});
            undirected[edge.node2->GetNodeIndex()].push_back({edge.node1, &edge});
        }
    }

    vector<bool> remaining(network->num_nodes, true);
    const auto is_sink = [&](const Node &node) {
        for (int child : node.set_children_indexes) {
            if (remaining[child]) {
                return false;
            }
        }

        const auto &neighbors = undirected[node.GetNodeIndex()];
        for (auto it = neighbors.begin(); it != neighbors.end(); ++it) {
            const int neighbor = it->neighbor->GetNodeIndex();
            if (!remaining[neighbor]) {
                continue;
            }
            const auto &adjacent = adjacencies.at(neighbor);
            for (auto other = it + 1; other != neighbors.end(); ++other) {
                const int index = other->neighbor->GetNodeIndex();
                if (remaining[index] && !adjacent.count(index)) {
                    return false;
                }
            }
            for (int parent : node.set_parent_indexes) {
                if (remaining[parent] && !adjacent.count(parent)) {
                    return false;
                }
            }
        }
        return true;
    };

    vector<PlannedDirection> directions;
    for (int removed = 0; removed < network->num_nodes; ++removed) {
        Node *sink = nullptr;
        // The node map is ordered by index, so eligible sinks are chosen deterministically.
        for (const auto &entry : network->map_idx_node_ptr) {
            if (remaining[entry.first] && is_sink(*entry.second)) {
                sink = entry.second;
                break;
            }
        }
        if (!sink) {
            throw fastpgm::ConsistentExtensionError("PC-stable: no consistent DAG extension for the partially directed graph.");
        }

        const int index = sink->GetNodeIndex();
        for (const auto &incident : undirected[index]) {
            if (remaining[incident.neighbor->GetNodeIndex()]) {
                directions.push_back({incident.neighbor, sink, incident.edge});
            }
        }
        // Every planned arrow points to the node leaving the residual graph.
        remaining[index] = false;
    }

    for (const auto &direction : directions) {
        network->SetParentChild(direction.parent, direction.sink);
        *direction.edge = Edge(direction.parent, direction.sink, TAIL, ARROW);
    }
    if (!directions.empty()) {
        network->topo_ord.clear();
    }
}

/**
 * find a root for each connected sub-graph of the resulting DAG.
 * sometimes pc-stable results in a DAG that contains multiple connected sub-graphs that are independent with each
 * other. this method is to identify each of the sub-graphs and return the roots for them.
 */
vector<int> StructureLearning::FindRootsInDAGForest() {
    vector<int> roots;
    vector<bool> visited(network->num_nodes, false);
    queue<int> que;

    // compute the in-degrees for each node
    int *in_degrees = new int[network->num_nodes];
    for (auto &i_n_p : network->map_idx_node_ptr) { // for each node
        auto node_idx = i_n_p.first;
        in_degrees[node_idx] = network->GetParentIdxesOfNode(node_idx).size();
    }

    while (1) {
        // find the node that has the most children from all the unvisited nodes with in-degree = 0
        int max_children = -1;
        int root = -1;
        for (int i = 0; i < network->num_nodes; ++i) {
            if (in_degrees[i] == 0 && visited[i] == false) {
                int num_children = network->GetChildrenIdxesOfNode(i).size();
                if (num_children > max_children) {
                    max_children = network->GetChildrenIdxesOfNode(i).size();
                    root = i;
                }
            }
        }
        // while loop exit condition: no unvisited node with in-degree = 0
        if (max_children == -1) {
            break;
        }
        visited[root] = true;
        que.push(root);
        roots.push_back(root);

        // do a bfs based on the root above, resulting in one of the sub-graph
        while (!que.empty()) {
            int current = que.front();
            que.pop();

            for (const int &child: network->GetChildrenIdxesOfNode(current)) {
                if (!visited[child]) {
                    visited[child] = true;
                    que.push(child);
                }
            }
            for (const int &parent: network->GetParentIdxesOfNode(current)) {
                if (!visited[parent]) {
                    visited[parent] = true;
                    que.push(parent);
                }
            }
        }
    }

    SAFE_DELETE_ARRAY(in_degrees);
    return roots;
}

/**
 * @brief: add a root node.
 * this method is used if the resulting network structure contains more than 1 connected sub-graphs. we add a `ROOT`
 * node to be the parent of each sub-graph's root identified by `FindRootsInDAGForest`.
 *      id: network->num_nodes
 *      name: ROOT
 *      type: discrete
 *      possible values: 0, 1
 */
void StructureLearning::AddRootNode(vector<int> &sub_roots) {
    // I think the added node should be discrete node
    DiscreteNode *root = new DiscreteNode(network->num_nodes);
    root->node_name = "ROOT";
    root->possible_values_ids["0"] = 0;
    root->possible_values_ids["1"] = 1;
    root->SetDomainSize(2);

    // set parent - child relationships. set `ROOT` as the parent of the variables in `sub_roots`
    for (const int &child_index: sub_roots) {
        Node* child_ptr = network->FindNodePtrByIndex(child_index);
        network->SetParentChild(root, child_ptr);
        Edge edge(root, child_ptr, TAIL, ARROW);
        network->vec_edges.push_back(edge);
        network->num_edges++;
    }

    network->map_idx_node_ptr[network->num_nodes] = root;
    network->num_nodes++;
}

void StructureLearning::SaveBNStructure(string struct_file) {
    ofstream out_file(struct_file);
    if (!out_file.is_open()) {
        fprintf(stderr, "Error in function %s!", __FUNCTION__);
        fprintf(stderr, "Unable to open file %s!", struct_file.c_str());
        exit(1);
    }

    string head = "number of nodes = " + to_string(network->num_nodes)
            + ", number of edges = " + to_string(network->num_edges);
    out_file << head << endl;

    if (!network->vec_edges.empty() && network->IsDAG()) {
        // DAG
        vector<int> topo = network->GetTopoOrd();

        int edge_count = 0;
        for (int i = 0; i < network->num_nodes; ++i) {
            int this_idx = topo[i];
            Node *this_ptr = network->FindNodePtrByIndex(this_idx);
            string this_name = this_ptr->node_name;

            for (const int &child_idx: this_ptr->set_children_indexes) {
                Node *child_ptr = network->FindNodePtrByIndex(child_idx);
                string child_name = child_ptr->node_name;
                string s_edge = to_string(edge_count) + ": "
                        + this_name + "/v" + to_string(this_idx) + " -> "
                        + child_name + "/v" + to_string(child_idx);
                out_file << s_edge << endl;
                edge_count++;
            }
        }
    } else {
        // CPDAG
        for (int i = 0; i < network->num_edges; ++i) {
            string s_edge = to_string(i) + ": ";
            Edge edge = network->vec_edges.at(i);
            Node *node1 = edge.GetNode1();
            Node *node2 = edge.GetNode2();
            if (!edge.IsDirected()) {
                s_edge += node1->node_name + "/v" + to_string(node1->GetNodeIndex()) + " -- "
                        + node2->node_name + "/v" + to_string(node2->GetNodeIndex());
            } else if (edge.GetEndPoint1() == TAIL){
                s_edge += node1->node_name + "/v" + to_string(node1->GetNodeIndex()) + " -> "
                        + node2->node_name + "/v" + to_string(node2->GetNodeIndex());
            } else {
                s_edge += node2->node_name + "/v" + to_string(node2->GetNodeIndex()) + " -> "
                        + node1->node_name + "/v" + to_string(node1->GetNodeIndex());
            }
            out_file << s_edge << endl;
        }
    }

    cout << "Learned structure has been saved in " << struct_file << endl;
    out_file.close();
}
