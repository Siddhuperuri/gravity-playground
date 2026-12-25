#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

#include "physics/Body.hpp"
#include "physics/ForceBlock.hpp"

namespace gravity {

// Barnes-Hut tree: distant groups of bodies pull as one mass, so forces cost O(N log N) instead of O(N^2).
// It never changes once built, so any number of threads may query it at once.
class Octree {
public:
    static constexpr int MAX_TREE_DEPTH = 21;  // bodies that still share a cell here share one leaf
    static constexpr int kLeafBodies = 8;

    struct Node {
        glm::dvec3 centerOfMass{0.0, 0.0, 0.0};
        double totalMass = 0.0;
        double size = 0.0;       // side of the cube
        double offCentre = 0.0;  // from the centre of the cube to the centre of mass
        int firstChild = -1;     // the children follow one another; -1 for a leaf
        int childCount = 0;      // empty eighths are left out
        int first = 0, last = 0;  // range of pulling bodies inside
    };

    explicit Octree(const std::vector<Body>& bodies);

    // Bodies are handed out in blocks of neighbours, which share one walk through the tree.
    int blockCount() const { return static_cast<int>((order_.size() + ForceBlock::kSize - 1) / ForceBlock::kSize); }
    const std::uint32_t* blockBodies(int block) const { return order_.data() + block * ForceBlock::kSize; }

    // Pulls on the bodies of one block. theta is the opening angle: larger is faster and rougher.
    // scratch only saves allocations; each thread needs its own.
    ForceBlock Accelerations(int block, double theta, double g, double softeningLength, std::vector<PointMass>& scratch) const;

private:
    void build(int at, glm::dvec3 centre, int depth);

    std::vector<std::uint32_t> order_;  // every body, neighbours close together
    std::vector<glm::dvec3> positions_;  // in that order
    std::vector<std::uint64_t> keys_;   // of the bodies that pull, sorted
    std::vector<PointMass> sources_;    // the same bodies; gm holds the mass
    std::vector<Node> nodes_;           // the root first; empty if nothing pulls
};

}
