#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mypaint::vision {

class GCGraph {
public:
    GCGraph() = default;

    void Reserve(size_t numNodes, size_t numUndirectedEdges);
    int AddNode();
    void AddTerminalWeights(int node, double sourceCap, double sinkCap);
    void AddEdge(int u, int v, double capUV, double capVU);

    double MaxFlow();
    bool InSourceSegment(int node) const noexcept;

    size_t NodeCount() const noexcept { return m_nodes.size(); }

private:
    enum TreeState : uint8_t {
        kTreeFree = 0,
        kTreeSource = 1,
        kTreeSink = 2
    };

    static constexpr int kParentNone = -1;
    static constexpr int kParentTerminal = -2;

    struct Node {
        double trCap = 0.0;
        int firstEdge = -1;
        int parentEdge = kParentNone;
        uint32_t ts = 0;
        uint32_t dist = 0;
        uint8_t tree = kTreeFree;
        uint8_t inActive = 0;
    };

    struct Edge {
        int dst = -1;
        int next = -1;
        double cap = 0.0;
    };

    void MakeActive(int node);
    void Augment(int edgeS2T);

    std::vector<Node> m_nodes;
    std::vector<Edge> m_edges;
    std::vector<int> m_active;
    std::vector<int> m_orphans;
    size_t m_activeHead = 0;
    uint32_t m_time = 0;
    double m_flow = 0.0;
};

} // namespace mypaint::vision
