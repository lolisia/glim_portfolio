#include "vision/GCGraph.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mypaint::vision {

void GCGraph::Reserve(size_t numNodes, size_t numUndirectedEdges) {
    m_nodes.reserve(numNodes);
    m_edges.reserve(numUndirectedEdges * 2);
}

int GCGraph::AddNode() {
    const int id = static_cast<int>(m_nodes.size());
    m_nodes.emplace_back();
    return id;
}

void GCGraph::AddTerminalWeights(int node, double sourceCap, double sinkCap) {
    if (node < 0 || static_cast<size_t>(node) >= m_nodes.size()) {
        return;
    }
    if (!std::isfinite(sourceCap) || !std::isfinite(sinkCap)) {
        return;
    }

    const double minCap = (std::min)(sourceCap, sinkCap);
    double s = sourceCap;
    double t = sinkCap;
    if (minCap < 0.0) {
        s -= minCap;
        t -= minCap;
        m_flow += minCap;
    }

    Node& n = m_nodes[static_cast<size_t>(node)];
    const double prev = n.trCap;
    const double sOld = (prev > 0.0) ? prev : 0.0;
    const double tOld = (prev < 0.0) ? -prev : 0.0;

    const double sNew = sOld + s;
    const double tNew = tOld + t;
    const double direct = (std::min)(sNew, tNew);

    m_flow += direct;
    n.trCap = sNew - tNew;
}

void GCGraph::AddEdge(int u, int v, double capUV, double capVU) {
    if (u < 0 || v < 0 || u == v) {
        return;
    }
    const size_t su = static_cast<size_t>(u);
    const size_t sv = static_cast<size_t>(v);
    if (su >= m_nodes.size() || sv >= m_nodes.size()) {
        return;
    }

    const double cUV = (std::isfinite(capUV) && capUV > 0.0) ? capUV : 0.0;
    const double cVU = (std::isfinite(capVU) && capVU > 0.0) ? capVU : 0.0;
    if (cUV <= 0.0 && cVU <= 0.0) {
        return;
    }

    const int eUV = static_cast<int>(m_edges.size());
    const int eVU = eUV + 1;

    Edge forward{};
    forward.dst = v;
    forward.next = m_nodes[su].firstEdge;
    forward.cap = cUV;
    m_nodes[su].firstEdge = eUV;

    Edge backward{};
    backward.dst = u;
    backward.next = m_nodes[sv].firstEdge;
    backward.cap = cVU;
    m_nodes[sv].firstEdge = eVU;

    m_edges.push_back(forward);
    m_edges.push_back(backward);
}

void GCGraph::MakeActive(int node) {
    Node& n = m_nodes[static_cast<size_t>(node)];
    if (!n.inActive) {
        n.inActive = 1;
        m_active.push_back(node);
    }
}

void GCGraph::Augment(int edgeS2T) {
    const int u = m_edges[static_cast<size_t>(edgeS2T ^ 1)].dst;
    const int v = m_edges[static_cast<size_t>(edgeS2T)].dst;

    // 1. Find bottleneck capacity along S -> ... -> u -> v -> ... -> T
    double bottleneck = m_edges[static_cast<size_t>(edgeS2T)].cap;

    int p = u;
    while (m_nodes[static_cast<size_t>(p)].parentEdge != kParentTerminal) {
        const int pe = m_nodes[static_cast<size_t>(p)].parentEdge;
        const int fwd = pe ^ 1;
        bottleneck = (std::min)(bottleneck, m_edges[static_cast<size_t>(fwd)].cap);
        p = m_edges[static_cast<size_t>(pe)].dst;
    }
    bottleneck = (std::min)(bottleneck, m_nodes[static_cast<size_t>(p)].trCap);

    int q = v;
    while (m_nodes[static_cast<size_t>(q)].parentEdge != kParentTerminal) {
        const int pe = m_nodes[static_cast<size_t>(q)].parentEdge;
        bottleneck = (std::min)(bottleneck, m_edges[static_cast<size_t>(pe)].cap);
        q = m_edges[static_cast<size_t>(pe)].dst;
    }
    bottleneck = (std::min)(bottleneck, -m_nodes[static_cast<size_t>(q)].trCap);

    if (bottleneck <= 0.0) {
        return;
    }

    // 2. Augment flow along path and collect saturated-parent orphans
    m_flow += bottleneck;
    m_orphans.clear();

    if (m_edges[static_cast<size_t>(edgeS2T)].cap <= bottleneck) {
        m_edges[static_cast<size_t>(edgeS2T)].cap = 0.0;
    } else {
        m_edges[static_cast<size_t>(edgeS2T)].cap -= bottleneck;
    }
    m_edges[static_cast<size_t>(edgeS2T ^ 1)].cap += bottleneck;

    p = u;
    while (m_nodes[static_cast<size_t>(p)].parentEdge != kParentTerminal) {
        const int pe = m_nodes[static_cast<size_t>(p)].parentEdge;
        const int fwd = pe ^ 1;
        const int parent = m_edges[static_cast<size_t>(pe)].dst;
        if (m_edges[static_cast<size_t>(fwd)].cap <= bottleneck) {
            m_edges[static_cast<size_t>(fwd)].cap = 0.0;
            m_nodes[static_cast<size_t>(p)].parentEdge = kParentNone;
            m_orphans.push_back(p);
        } else {
            m_edges[static_cast<size_t>(fwd)].cap -= bottleneck;
        }
        m_edges[static_cast<size_t>(pe)].cap += bottleneck;
        p = parent;
    }
    m_nodes[static_cast<size_t>(p)].trCap -= bottleneck;
    if (m_nodes[static_cast<size_t>(p)].trCap <= 0.0) {
        m_nodes[static_cast<size_t>(p)].trCap = 0.0;
        m_nodes[static_cast<size_t>(p)].parentEdge = kParentNone;
        m_orphans.push_back(p);
    }

    q = v;
    while (m_nodes[static_cast<size_t>(q)].parentEdge != kParentTerminal) {
        const int pe = m_nodes[static_cast<size_t>(q)].parentEdge;
        const int parent = m_edges[static_cast<size_t>(pe)].dst;
        if (m_edges[static_cast<size_t>(pe)].cap <= bottleneck) {
            m_edges[static_cast<size_t>(pe)].cap = 0.0;
            m_nodes[static_cast<size_t>(q)].parentEdge = kParentNone;
            m_orphans.push_back(q);
        } else {
            m_edges[static_cast<size_t>(pe)].cap -= bottleneck;
        }
        m_edges[static_cast<size_t>(pe ^ 1)].cap += bottleneck;
        q = parent;
    }
    m_nodes[static_cast<size_t>(q)].trCap += bottleneck;
    if (m_nodes[static_cast<size_t>(q)].trCap >= 0.0) {
        m_nodes[static_cast<size_t>(q)].trCap = 0.0;
        m_nodes[static_cast<size_t>(q)].parentEdge = kParentNone;
        m_orphans.push_back(q);
    }

    // 3. Adoption stage
    ++m_time;
    if (m_time == 0) {
        for (auto& node : m_nodes) {
            node.ts = 0;
        }
        m_time = 1;
    }

    size_t orphanHead = 0;
    while (orphanHead < m_orphans.size()) {
        const int o = m_orphans[orphanHead++];
        const uint8_t tree = m_nodes[static_cast<size_t>(o)].tree;
        if (tree == kTreeFree) {
            continue;
        }

        int bestEdge = -1;
        uint32_t bestDist = (std::numeric_limits<uint32_t>::max)();

        for (int e = m_nodes[static_cast<size_t>(o)].firstEdge; e != -1; e = m_edges[static_cast<size_t>(e)].next) {
            const int nbr = m_edges[static_cast<size_t>(e)].dst;
            if (m_nodes[static_cast<size_t>(nbr)].tree != tree) {
                continue;
            }

            const double cap = (tree == kTreeSource)
                ? m_edges[static_cast<size_t>(e ^ 1)].cap
                : m_edges[static_cast<size_t>(e)].cap;
            if (cap <= 0.0) {
                continue;
            }

            int cur = nbr;
            uint32_t hops = 0;
            uint32_t baseDist = 0;
            bool validOrigin = false;

            while (true) {
                const Node& cn = m_nodes[static_cast<size_t>(cur)];
                if (cn.ts == m_time) {
                    baseDist = cn.dist;
                    validOrigin = true;
                    break;
                }
                if (cn.parentEdge == kParentTerminal) {
                    baseDist = 1;
                    validOrigin = true;
                    m_nodes[static_cast<size_t>(cur)].ts = m_time;
                    m_nodes[static_cast<size_t>(cur)].dist = 1;
                    break;
                }
                if (cn.parentEdge == kParentNone) {
                    validOrigin = false;
                    break;
                }
                ++hops;
                cur = m_edges[static_cast<size_t>(cn.parentEdge)].dst;
            }

            if (validOrigin) {
                const uint32_t totalDist = hops + baseDist;
                int walk = nbr;
                uint32_t d = totalDist;
                while (walk != cur) {
                    Node& wn = m_nodes[static_cast<size_t>(walk)];
                    wn.ts = m_time;
                    wn.dist = d;
                    --d;
                    walk = m_edges[static_cast<size_t>(wn.parentEdge)].dst;
                }
                if (totalDist < bestDist) {
                    bestDist = totalDist;
                    bestEdge = e;
                }
            }
        }

        if (bestEdge != -1) {
            Node& on = m_nodes[static_cast<size_t>(o)];
            on.parentEdge = bestEdge;
            on.ts = m_time;
            on.dist = bestDist + 1;
        } else {
            for (int e = m_nodes[static_cast<size_t>(o)].firstEdge; e != -1; e = m_edges[static_cast<size_t>(e)].next) {
                const int nbr = m_edges[static_cast<size_t>(e)].dst;
                Node& nn = m_nodes[static_cast<size_t>(nbr)];
                if (nn.tree == kTreeFree) {
                    continue;
                }

                if ((nn.tree == kTreeSource && m_edges[static_cast<size_t>(e ^ 1)].cap > 0.0) ||
                    (nn.tree == kTreeSink && m_edges[static_cast<size_t>(e)].cap > 0.0)) {
                    MakeActive(nbr);
                }

                if (nn.tree == tree && nn.parentEdge == (e ^ 1)) {
                    nn.parentEdge = kParentNone;
                    m_orphans.push_back(nbr);
                }
            }

            Node& on = m_nodes[static_cast<size_t>(o)];
            on.tree = kTreeFree;
            on.parentEdge = kParentNone;
        }
    }
}

double GCGraph::MaxFlow() {
    m_active.clear();
    m_activeHead = 0;
    m_orphans.clear();
    m_time = 0;

    const size_t n = m_nodes.size();
    for (size_t i = 0; i < n; ++i) {
        Node& node = m_nodes[i];
        node.ts = 0;
        node.inActive = 0;
        if (node.trCap > 0.0) {
            node.tree = kTreeSource;
            node.parentEdge = kParentTerminal;
            node.dist = 1;
            MakeActive(static_cast<int>(i));
        } else if (node.trCap < 0.0) {
            node.tree = kTreeSink;
            node.parentEdge = kParentTerminal;
            node.dist = 1;
            MakeActive(static_cast<int>(i));
        } else {
            node.tree = kTreeFree;
            node.parentEdge = kParentNone;
            node.dist = 0;
        }
    }

    while (m_activeHead < m_active.size()) {
        const int curr = m_active[m_activeHead++];
        m_nodes[static_cast<size_t>(curr)].inActive = 0;
        if (m_activeHead > 4096 && m_activeHead * 2 >= m_active.size()) {
            m_active.erase(m_active.begin(), m_active.begin() + static_cast<std::ptrdiff_t>(m_activeHead));
            m_activeHead = 0;
        }

        const uint8_t currTree = m_nodes[static_cast<size_t>(curr)].tree;
        if (currTree == kTreeFree) {
            continue;
        }

        bool augmented = false;
        for (int e = m_nodes[static_cast<size_t>(curr)].firstEdge; e != -1; e = m_edges[static_cast<size_t>(e)].next) {
            const double cap = (currTree == kTreeSource)
                ? m_edges[static_cast<size_t>(e)].cap
                : m_edges[static_cast<size_t>(e ^ 1)].cap;
            if (cap <= 0.0) {
                continue;
            }

            const int nbr = m_edges[static_cast<size_t>(e)].dst;
            const uint8_t nbrTree = m_nodes[static_cast<size_t>(nbr)].tree;
            if (nbrTree == kTreeFree) {
                Node& nn = m_nodes[static_cast<size_t>(nbr)];
                nn.tree = currTree;
                nn.parentEdge = e ^ 1;
                nn.ts = m_nodes[static_cast<size_t>(curr)].ts;
                nn.dist = m_nodes[static_cast<size_t>(curr)].dist + 1;
                MakeActive(nbr);
            } else if (nbrTree != currTree) {
                const int edgeS2T = (currTree == kTreeSource) ? e : (e ^ 1);
                Augment(edgeS2T);
                augmented = true;
                break;
            }
        }

        if (augmented && m_nodes[static_cast<size_t>(curr)].tree != kTreeFree) {
            MakeActive(curr);
        }
    }

    return m_flow;
}

bool GCGraph::InSourceSegment(int node) const noexcept {
    if (node < 0 || static_cast<size_t>(node) >= m_nodes.size()) {
        return false;
    }
    return m_nodes[static_cast<size_t>(node)].tree == kTreeSource;
}

} // namespace mypaint::vision
