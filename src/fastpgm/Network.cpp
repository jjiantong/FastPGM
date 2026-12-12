#pragma clang diagnostic push
#pragma ide diagnostic ignored "openmp-use-default-none"

#include "fastpgm/Network.h"
#include "fastpgm/DiscreteNode.h"
#include "fastpgm/ContinuousNode.h"

#include <cstdint>
#include <limits>
#include <stdexcept>

Network::Network(): Network(true) {}

Network::Network(bool pure_disc) {
  this->pure_discrete = pure_disc;
}

Network::Network(vector<Node*> nodes, string name) {
    this->network_name = name;
    this->num_nodes = nodes.size();
    this->pure_discrete = true;
    for(auto &n: nodes) {
        if(!n->is_discrete) {
            this->pure_discrete = false;
            break;
        }
    }

    for (auto &n: nodes) {
        int index = n->GetNodeIndex();
        map_idx_node_ptr[index] = n;
    }
}

Network::Network(Network &net) {
  //need to test correctness

  network_name = net.network_name;
  num_nodes = net.num_nodes;
  pure_discrete = net.pure_discrete;
  vec_default_elim_ord = net.vec_default_elim_ord;
  topo_ord = net.GetTopoOrd();//this sequence/order is used for variable elimination.

  //copy the map for mapping id to node ptr
  map_idx_node_ptr = net.map_idx_node_ptr;
  for (int i = 0; i < num_nodes; ++i) {
    auto old_node = map_idx_node_ptr.at(i);
    Node *n = nullptr;
    if (old_node->is_discrete) {
      auto disc_old_node = (DiscreteNode*)old_node;
      n = new DiscreteNode(*disc_old_node);
    } else {
      auto cont_old_node = (ContinuousNode*)old_node;
      n = new ContinuousNode(*cont_old_node);
    }
    map_idx_node_ptr[i] = n;
  }
}

Network::~Network() {
    ClearGraph();
}

void Network::ClearGraph() noexcept {
    pts.clear();
    vec_edges.clear();
    topo_ord.clear();
    vec_default_elim_ord.clear();
    for (const auto &entry : map_idx_node_ptr) {
        delete entry.second;
    }
    map_idx_node_ptr.clear();
    num_nodes = 0;
    num_edges = 0;
}

/**
 * @brief: find node ptr by id
 */
Node* Network::FindNodePtrByIndex(const int &index) const {
    if (index < 0 || index >= num_nodes) {  // The node indexes are consecutive integers start at 0.
        fprintf(stderr, "Error in function %s! \nInvalid index [%d]!", __FUNCTION__, index);
        exit(1);
    }
    return map_idx_node_ptr.at(index);
}

/**
 * @brief: find node ptr by name
 */
Node* Network::FindNodePtrByName(const string &name) const {
  Node* node_ptr = nullptr;
  for (const auto &i_n_ptr : map_idx_node_ptr) {
    auto n_ptr = i_n_ptr.second;
    if (n_ptr->node_name==name) {
      node_ptr = n_ptr;
      break;
    }
  }
  return node_ptr;
}

int Network::GetUndirectedEdge(Node *node1, Node *node2) {
    Edge edge(node1, node2);
    vector<Edge>::iterator it = find(vec_edges.begin(), vec_edges.end(), edge);
    if (it == vec_edges.end()) {
        // vec_edges does not contain edge
        return -1;
    } else {
        return distance(vec_edges.begin(), it);
    }
}

int Network::GetDirectedEdge(Node *node1, Node *node2) {
    Edge edge(node1, node2, TAIL, ARROW);
    vector<Edge>::iterator it = find(vec_edges.begin(), vec_edges.end(), edge);
    if (it == vec_edges.end()) {
        // vec_edges does not contain edge
        return -1;
    } else {
        return distance(vec_edges.begin(), it);
    }
}

int Network::GetDirectedEdgeFromEdgeOrder(const vector<Edge> &edge_order, Node *node1, Node *node2) {
    Edge edge(node1, node2, TAIL, ARROW);
    auto it = find(edge_order.begin(), edge_order.end(), edge);
    if (it == edge_order.end()) {
        return -1;
    } else {
        return distance(edge_order.begin(), it);
    }
}

int Network::GetEdge(Node *node1, Node *node2) {
    for (int i = 0; i < vec_edges.size(); ++i) {
        if (vec_edges.at(i).GetNode1() == node1 && vec_edges.at(i).GetNode2() == node2 ||
            vec_edges.at(i).GetNode2() == node1 && vec_edges.at(i).GetNode1() == node2) {
            return i;
        }
    }
    return -1;
}

void Network::PrintEdges() {
    for (int i = 0; i < num_edges; ++i) {
        cout << i << ": ";
        Edge edge = vec_edges.at(i);
        Node *node1 = edge.GetNode1();
        Node *node2 = edge.GetNode2();
        if (!edge.IsDirected()) {
            cout << node1->node_name << " (" << node1->GetNodeIndex() << ") -- " <<
                    node2->node_name << " (" << node2->GetNodeIndex() << ")" << endl;
        } else if (edge.GetEndPoint1() == TAIL){
            cout << node1->node_name << " (" << node1->GetNodeIndex() << ") -> " <<
                 node2->node_name << " (" << node2->GetNodeIndex() << ")" << endl;
        } else {
            cout << node2->node_name << " (" << node2->GetNodeIndex() << ") -> " <<
                 node1->node_name << " (" << node1->GetNodeIndex() << ")" << endl;
        }
    }
    cout << "num nodes = " << num_nodes << endl;
    cout << "num edges = " << num_edges << endl;
}

void Network::CheckEdges() { // used for test
    int parents = 0;
    int children = 0;
    for (const auto &i_n_ptr : map_idx_node_ptr) {
        auto n_ptr = i_n_ptr.second;
        parents += n_ptr->set_parent_indexes.size();
        children += n_ptr->set_children_indexes.size();
    }
    cout << "num edges from parents = " << parents << endl;
    cout << "num edges from children = " << children << endl;
}

/**
 * @brief: add an edge/arc to the network
 * @return true if not form a circle; false if form a circle (also delete the added arc)
 */
bool Network::AddDirectedEdge(int p_index, int c_index) {
    // first check the two nodes
//    if(!(NodeIsInNetwork(p_index) && NodeIsInNetwork(c_index))) {
//        fprintf(stderr, "Error in function [%s].\nNode [%d] and/or [%d] do not belong to this network!",
//                __FUNCTION__, p_index, c_index);
//        exit(1);
//    }

    Node* node1 = FindNodePtrByIndex(p_index);
    Node* node2 = FindNodePtrByIndex(c_index);
    SetParentChild(node1, node2); // set parent and child relationship

    bool contain_circle = ContainCircle();
    // the edge/arc shouldn't be added, because it leads to loops in the network.
    if (contain_circle) {
        RemoveParentChild(node1, node2);
    } else {
        Edge edge(node1, node2, TAIL, ARROW);
        vec_edges.push_back(edge);
    }

    return !contain_circle;
}

bool Network::DeleteDirectedEdge(int p_index, int c_index) {
    // first check the two nodes
//    if(!(NodeIsInNetwork(p_index) && NodeIsInNetwork(c_index))) {
//        fprintf(stderr, "Error in function [%s].\nNode [%d] and/or [%d] do not belong to this network!",
//                __FUNCTION__, p_index, c_index);
//        exit(1);
//    }

    Node* node1 = FindNodePtrByIndex(p_index);
    Node* node2 = FindNodePtrByIndex(c_index);

    int pos = GetDirectedEdge(node1, node2);
    if (pos == -1) {
        return false;
    } else {
        RemoveParentChild(node1, node2);
        vec_edges.erase(vec_edges.begin() + pos);
//        --num_edges;
        return true;
    }
}

/**
 * @brief: add an undirected edge/arc to the network
 * have an order
 */
void Network::AddUndirectedEdge(int p_index, int c_index) {
    // first check the two nodes
//    if(!(NodeIsInNetwork(p_index) && NodeIsInNetwork(c_index))) {
//        fprintf(stderr, "Error in function [%s].\nNode [%d] and/or [%d] do not belong to this network!",
//                __FUNCTION__, p_index, c_index);
//        exit(1);
//    }

    Node* node1 = FindNodePtrByIndex(p_index);
    Node* node2 = FindNodePtrByIndex(c_index);

    Edge edge(node1, node2);
    vec_edges.push_back(edge);
//    ++num_edges; // TODO

//    if (GetUndirectedEdge(node1, node2) == -1) {
//        // vec_edges does not contain edge: add edge
//        Edge edge(node1, node2);
//        vec_edges.push_back(edge);
//        ++num_edges;
//    }
}

bool Network::DeleteUndirectedEdge(int p_index, int c_index) {
    // first check the two nodes
//    if(!(NodeIsInNetwork(p_index) && NodeIsInNetwork(c_index))) {
//        fprintf(stderr, "Error in function [%s].\nNode [%d] and/or [%d] do not belong to this network!",
//                __FUNCTION__, p_index, c_index);
//        exit(1);
//    }

    // check the order
    if (p_index > c_index) {
        int tmp = p_index;
        p_index = c_index;
        c_index = tmp;
    }

    Node* node1 = FindNodePtrByIndex(p_index);
    Node* node2 = FindNodePtrByIndex(c_index);

    int pos = GetUndirectedEdge(node1, node2);
    if (pos == -1) {
        return false;
    } else {
        vec_edges.erase(vec_edges.begin() + pos);
//        --num_edges;
        return true;
    }
}

namespace {

constexpr std::int64_t CompleteGraphEdgeCount(std::int64_t n) {
    return n * (n - 1) / 2;
}

constexpr std::int64_t CompleteGraphRowStart(std::int64_t n, int i) {
    return (2 * n - i - 1) * i / 2;
}

} // namespace

void Network::GenerateUndirectedCompleteGraph() {
    if (num_nodes < 0) {
        throw std::invalid_argument("Undirected complete graph cannot have a negative node count: " +
                                    std::to_string(num_nodes) + ".");
    }

    const auto edge_count = CompleteGraphEdgeCount(num_nodes);
    const auto max_edge_count = std::min<std::uintmax_t>(std::numeric_limits<int>::max(), vec_edges.max_size());
    if (static_cast<std::uintmax_t>(edge_count) > max_edge_count) {
        throw std::length_error("Undirected complete graph with " + std::to_string(num_nodes) +
                                " nodes requires " + std::to_string(edge_count) +
                                " edges, exceeding the supported maximum of " + std::to_string(max_edge_count) + ".");
    }

    vec_edges.resize(static_cast<vector<Edge>::size_type>(edge_count));
    num_edges = static_cast<int>(edge_count);

    for (int i = 0; i + 1 < num_nodes; ++i) {
        const auto row_start = CompleteGraphRowStart(num_nodes, i);
        for (int j = i + 1; j < num_nodes; ++j) {
            const auto index = static_cast<vector<Edge>::size_type>(row_start + (j - i - 1));
            Edge edge(FindNodePtrByIndex(i), FindNodePtrByIndex(j));
            vec_edges[index] = edge;
        }
    }
}

/**
 * @brief: to check whether two nodes are adjacent
 * which also means whether an edge (either directed and undirected) between two nodes exists
 */
bool Network::IsAdjacentTo(const map<int, map<int, double>> &adjacencies, int node_idx1, int node_idx2) {
    set<int> adjacent_nodes;
    for (auto it = adjacencies.at(node_idx1).begin(); it != adjacencies.at(node_idx1).end(); ++it) {
        adjacent_nodes.insert((*it).first);
    }

    return adjacent_nodes.find(node_idx2) != adjacent_nodes.end();
}

/**
 * @brief: to check whether an edge from node1->node2 exists
 * the way is to check whether node1 is a parent of node2
 */
bool Network::IsDirectedFromTo(int node_idx1, int node_idx2) {
    Node* node1 = FindNodePtrByIndex(node_idx1);
    Node* node2 = FindNodePtrByIndex(node_idx2);
    return node2->IsParentOfThisNode(node1);
}

/**
 * @brief: to check whether an edge node1--node2 exists
 * the way is to check three conditions:
 *      1) node1 is adjacent to node2 (via IsAdjacentTo)
 *      2) node1 is not a parent of node2 (via IsDirectedFromTo)
 *      3) node2 is not a parent of node1 (via IsDirectedFromTo)
 */
bool Network::IsUndirected(const map<int, map<int, double>> &adjacencies, int node_idx1, int node_idx2) {
    return (IsAdjacentTo(adjacencies, node_idx1, node_idx2) &&
            !IsDirectedFromTo(node_idx1, node_idx2) &&
            !IsDirectedFromTo(node_idx2, node_idx1));
}

/**
 * @brief: set parent and child relationship.
 * @param p: parent node ptr
 * @param c: child node ptr
 * add c to p as a child, and add p to c as a parent
 */
void Network::SetParentChild(Node *p, Node *c) {
    p->AddChild(c);
    c->AddParent(p);
}

/**
 * @brief: remove parent child relationship using pointers
 * @param p: parent node ptr
 * @param c: child node ptr
 */
void Network::RemoveParentChild(Node *p, Node *c) {
//  if (map_idx_node_ptr.find(p->GetNodeIndex()) == map_idx_node_ptr.end()
//      ||
//      map_idx_node_ptr.find(c->GetNodeIndex())==map_idx_node_ptr.end()) {
//    fprintf(stderr, "Error in function [%s].\nThe nodes [%d] and [%d] do not belong to this network!",
//            __FUNCTION__, p->GetNodeIndex(), c->GetNodeIndex());
//    exit(1);
//  }//end checking whether the nodes belong to the network
  p->RemoveChild(c);
  c->RemoveParent(p);
}

set<int> Network::GetParentIdxesOfNode(int node_index) {
    set<int> set_par_idxes;
    Node *node = FindNodePtrByIndex(node_index);
    for (const auto &idx : node->set_parent_indexes) { // "set_parent_indexes" contains both discrete and continuous parents
        set_par_idxes.insert(idx);
    }
    return set_par_idxes;
}

set<int> Network::GetChildrenIdxesOfNode(int node_index) {
    set<int> set_chi_idxes;
    Node *node = FindNodePtrByIndex(node_index);
    for (const auto &idx : node->set_children_indexes) {
        set_chi_idxes.insert(idx);
    }
    return set_chi_idxes;
}

/**
 * @brief: obtain topological order
 * @return a vector<int>, the elements is the indexes of the nodes
 */
vector<int> Network::GetTopoOrd() {
  if (topo_ord.empty()) {
    this->GenTopoOrd();
  }
  return topo_ord;
}

/*!
 * @brief: generate the topological order
 * @return a vector<int>, the elements is the indexes of the nodes
 * generate 1. a directed adjacency matrix and 2. an in-degree array to generate the topological order
 */
// TODO: maybe not need to generate a directed adjacency matrix
// just use in-degree array and "set_children_indexes" to generate the ordering
vector<int> Network::GenTopoOrd() {

    if (this->pure_discrete) {
        // convert the network to a directed adjacency matrix (n*n)
        // direct: p->c (i.e., graph[p][c] = 1)
        int **graph = new int*[num_nodes];
        for (int i=0; i<num_nodes; ++i) {
            graph[i] = new int[num_nodes]();
        }
        int *in_degrees = new int[num_nodes]();

        for (auto &i_n_p : map_idx_node_ptr) { // for each node
            auto n_i = i_n_p.first;
            for (const auto &c_i : GetChildrenIdxesOfNode(n_i)) {
                graph[n_i][c_i] = 1;
                in_degrees[c_i] += 1;
            }
        }

        topo_ord = TopoSortOfDAGZeroInDegreeFirst(graph, in_degrees, num_nodes);

        for (int i=0; i<num_nodes; ++i) {
            SAFE_DELETE_ARRAY(graph[i]);
        }
        SAFE_DELETE_ARRAY(graph);
        SAFE_DELETE_ARRAY(in_degrees);
    }
//  else { // TODO: double-check, not check for the continuous cases
//
//    // If the network is not pure discrete, then it is conditional Gaussian.
//    // Discrete nodes should not have continuous parents.
//    // Continuous nodes can have both discrete and continuous parents.
//    // In topological ordering, all discrete nodes should occur before any continuous node.
//    // todo: test correctness of the case of Gaussian network
//
//    set<Node*> set_disc_node_ptr, set_cont_node_ptr;
//    for (const auto &i_n_p : map_idx_node_ptr) {
//      auto n_p = i_n_p.second;
//      if (n_p->is_discrete) {
//        set_disc_node_ptr.insert(n_p);
//      } else {
//        set_cont_node_ptr.insert(n_p);
//      }
//    }
//    int **graph_disc = new int*[set_disc_node_ptr.size()];
//    int **graph_cont = new int*[set_cont_node_ptr.size()];
//    for (int i=0; i<set_disc_node_ptr.size(); ++i) {
//      graph_disc[i] = new int[set_disc_node_ptr.size()]();
//    }
//    for (int i=0; i<set_cont_node_ptr.size(); ++i) {
//      graph_disc[i] = new int[set_disc_node_ptr.size()]();
//      graph_cont[i] = new int[set_cont_node_ptr.size()]();
//    }
//
//    // Generate the ordering for discrete nodes.
//    map<int, int> disc_order_index, disc_index_order;
//    int disc_ord = 0;
//    for (const auto &n_p : set_disc_node_ptr) {
//      disc_order_index[disc_ord] = n_p->GetNodeIndex();
//      disc_index_order[n_p->GetNodeIndex()] = disc_ord;
//      ++disc_ord;
//    }
//    for (const auto &n_p : set_disc_node_ptr) {
//      for (const auto &c_p : GetChildrenPtrsOfNode(n_p->GetNodeIndex())) {
//        if (!c_p->is_discrete) { continue; }
//        graph_disc[ disc_index_order[n_p->GetNodeIndex()] ]
//                  [ disc_index_order[c_p->GetNodeIndex()] ] = 1;
//      }
//    }
//    vector<int> topo_ord_disc = TopoSortOfDAGZeroInDegreeFirst(graph_disc, set_disc_node_ptr.size());
//
//    // Generate the ordering for continuous nodes.
//    map<int, int> cont_order_index, cont_index_order;
//    int cont_ord = 0;
//    for (const auto &n_p : set_cont_node_ptr) {
//      cont_order_index[cont_ord] = n_p->GetNodeIndex();
//      cont_index_order[n_p->GetNodeIndex()] = cont_ord;
//      ++cont_ord;
//    }
//    for (const auto &n_p : set_cont_node_ptr) {
//      for (const auto &c_p : GetChildrenPtrsOfNode(n_p->GetNodeIndex())) { // TODO: use "GetChildrenIdxesOfNode"
//        graph_cont[ cont_index_order[n_p->GetNodeIndex()] ]
//                  [ cont_index_order[c_p->GetNodeIndex()] ] = 1;
//      }
//    }
//    vector<int> topo_ord_cont = TopoSortOfDAGZeroInDegreeFirst(graph_cont, set_cont_node_ptr.size());
//    // Restore the index from the ordering.
//    for (auto &o : topo_ord_cont) {
//      o = cont_order_index[o];
//    }
//
//    // Concatinate topo_ord_disc and topo_ord_cont.
//    topo_ord_disc.insert(topo_ord_disc.end(), topo_ord_cont.begin(), topo_ord_cont.end());
//    this->topo_ord = topo_ord_disc;
//
//    for (int i=0; i<set_disc_node_ptr.size(); ++i) {
//        SAFE_DELETE_ARRAY(graph_disc[i]);
//    }
//    for (int i=0; i<set_cont_node_ptr.size(); ++i) {
//        SAFE_DELETE_ARRAY(graph_cont[i]);
//    }
//      SAFE_DELETE_ARRAY(graph_disc);
//      SAFE_DELETE_ARRAY(graph_cont);
//  }
  return topo_ord;
}

/**
 * @brief: convert network to a dense directed adjacency matrix (n*n)
 */
int** Network::ConvertDAGToAdjacencyMatrix() {
    int **matrix = new int* [num_nodes];
    for (int i=0; i<num_nodes; ++i) {
        matrix[i] = new int[num_nodes]();
    }

    // direct: node_ptr->child_ptr (i.e., graph[node_ptr][child_ptr] = 1)
    for (const auto &id_node_ptr : map_idx_node_ptr) { // for each node
        int node_idx = id_node_ptr.first;

        for (const auto &child_idx : GetChildrenIdxesOfNode(node_idx)) {
            matrix[node_idx][child_idx] = 1;
        }
    }
    return matrix;
}

/**
 * @brief: check if network has loops.
 */
bool Network::ContainCircle() {
    int **graph = new int*[num_nodes];
    for (int i=0; i<num_nodes; ++i) {
        graph[i] = new int[num_nodes]();
    }
    int *in_degrees = new int[num_nodes]();
    for (int i = 0; i < num_nodes; ++i) {
        in_degrees[i] = 0;
    }

    for (auto &i_n_p : map_idx_node_ptr) { // for each node
        auto n_i = i_n_p.first;
        for (const auto &c_i : GetChildrenIdxesOfNode(n_i)) {
            graph[n_i][c_i] = 1;
            in_degrees[c_i] += 1;
        }
    }

    bool result = DirectedGraphContainsCircle(graph, in_degrees, num_nodes);

    for (int i = 0; i < num_nodes; ++i) {
        SAFE_DELETE_ARRAY(graph[i]);
    }
    SAFE_DELETE_ARRAY(graph);
    SAFE_DELETE_ARRAY(in_degrees);
    return result;
}

/**
 * @brief: order the edges based on the topological order of the nodes
 * according to Chickering, "A Transformational Characterization of Equivalent Bayesian Network Structures", 1995
 */
vector<Edge> Network::OrderEdge() {
    // Keep the topological order local so evaluating a reference does not change its cache.
    vector<int> in_degrees(num_nodes);
    vector<int> topo_order;
    for (int node = 0; node < num_nodes; ++node) {
        in_degrees[node] = FindNodePtrByIndex(node)->set_parent_indexes.size();
        if (in_degrees[node] == 0) {
            topo_order.push_back(node);
        }
    }
    for (std::size_t i = 0; i < topo_order.size(); ++i) {
        for (int child : FindNodePtrByIndex(topo_order[i])->set_children_indexes) {
            if (--in_degrees[child] == 0) {
                topo_order.push_back(child);
            }
        }
    }
    if (topo_order.size() != static_cast<std::size_t>(num_nodes) || !IsDAG()) {
        throw std::logic_error("Cannot order the edges of a non-DAG reference graph.");
    }

    vector<Edge> edge_order;
    edge_order.reserve(vec_edges.size());
    for (std::size_t j = 0; j < topo_order.size(); ++j) {
        Node *child = FindNodePtrByIndex(topo_order[j]);
        if (child->set_parent_indexes.empty()) {
            continue;
        }
        // Group edges by child, visiting its parents in descending topological order.
        for (std::size_t k = j; k > 0; --k) {
            const int parent = topo_order[k - 1];
            if (child->set_parent_indexes.count(parent)) {
                const int pos = GetDirectedEdge(FindNodePtrByIndex(parent), child);
                edge_order.push_back(vec_edges.at(pos));
                edge_order.back().is_ordered = true;
            }
        }
    }
    if (edge_order.size() != vec_edges.size()) {
        throw std::logic_error("Reference graph edge list and parent relationships disagree.");
    }
    return edge_order;
}

/** Label the local edge order according to Chickering's Find-Compelled algorithm. */
void Network::FindCompelled(vector<Edge> &edge_order) {
    for (auto &edge : edge_order) {
        edge.label = REVERSIBLE;
    }
    for (auto first = edge_order.begin(); first != edge_order.end();) {
        Node *x = first->node1;
        Node *y = first->node2;
        const auto last = std::find_if(first + 1, edge_order.end(), [y](const Edge &edge) {
            return edge.node2 != y;
        });

        bool compel_all = false;
        for (int parent : x->set_parent_indexes) {
            Node *w = FindNodePtrByIndex(parent);
            const int wx = GetDirectedEdgeFromEdgeOrder(edge_order, w, x);
            if (edge_order.at(wx).label == COMPELLED) {
                if (!y->set_parent_indexes.count(parent)) {
                    compel_all = true;
                    break;
                }
                const int wy = GetDirectedEdgeFromEdgeOrder(edge_order, w, y);
                edge_order.at(wy).label = COMPELLED;
            }
        }
        // A second parent of y that is not a parent of x forms an unshielded collider.
        if (compel_all || std::any_of(first + 1, last, [x](const Edge &edge) {
                return !x->set_parent_indexes.count(edge.node1->GetNodeIndex());
            })) {
            for (auto edge = first; edge != last; ++edge) {
                edge->label = COMPELLED;
            }
        }
        first = last;
    }
}

/** Check whether all stored edges are directed. The empty graph is a DAG. */
bool Network::IsDAG() const {
    return std::all_of(vec_edges.begin(), vec_edges.end(), [](const Edge &edge) {
        return edge.end_point1 != edge.end_point2;
    });
}


#pragma clang diagnostic pop