#include "physics/Octree.hpp"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <limits>
#include <utility>

namespace gravity {
namespace {

// Leaves two gaps after every one of the 21 bits.
std::uint64_t spread(std::uint32_t value) {
    std::uint64_t v = value & 0x1FFFFFu;
    v = (v | v << 32) & 0x001F00000000FFFFull;
    v = (v | v << 16) & 0x001F0000FF0000FFull;
    v = (v | v << 8) & 0x100F00F00F00F00Full;
    v = (v | v << 4) & 0x10C30C30C30C30C3ull;
    return (v | v << 2) & 0x1249249249249249ull;
}

std::uint32_t gridCell(double offset, double size) {
    const double cell = offset / size * 2097152.0;
    return cell > 0.0 ? static_cast<std::uint32_t>(std::min(cell, 2097151.0)) : 0u;  // also catches NaN
}

}

// Sorting along a Z-shaped curve puts the bodies of every cell next to each other, whatever its size.
Octree::Octree(const std::vector<Body>& bodies) {
    glm::dvec3 low(std::numeric_limits<double>::infinity()), high(-low);
    for (const Body& b : bodies) {
        if (!std::isfinite(b.position.x) || !std::isfinite(b.position.y) || !std::isfinite(b.position.z)) continue;
        low = glm::min(low, b.position);
        high = glm::max(high, b.position);
    }
    const double size = std::max({high.x - low.x, high.y - low.y, high.z - low.z});

    std::vector<std::pair<std::uint64_t, std::uint32_t>> sorted;
    sorted.reserve(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const glm::dvec3 offset = bodies[i].position - low;
        sorted.emplace_back(spread(gridCell(offset.x, size)) | spread(gridCell(offset.y, size)) << 1 | spread(gridCell(offset.z, size)) << 2,
                            static_cast<std::uint32_t>(i));
    }
    std::sort(sorted.begin(), sorted.end());

    for (const auto& entry : sorted) {
        const Body& b = bodies[entry.second];
        order_.push_back(entry.second);
        positions_.push_back(b.position);
        if (!b.affectsGravity || !(b.mass > 0.0)) continue;
        keys_.push_back(entry.first);
        sources_.push_back({b.position.x, b.position.y, b.position.z, b.mass});
    }
    if (sources_.empty()) return;
    nodes_.reserve(sources_.size());
    Node root;
    root.size = size;
    root.last = static_cast<int>(sources_.size());
    nodes_.push_back(root);
    build(0, low + 0.5 * size, 0);  // of the cube, not of the bodies: a disc fills only a slice of it
}

void Octree::build(int at, glm::dvec3 centre, int depth) {
    Node node = nodes_[static_cast<std::size_t>(at)];  // a copy, because the vector grows
    glm::dvec3 weighted(0.0);
    if (node.last - node.first <= kLeafBodies || depth == MAX_TREE_DEPTH) {
        for (int i = node.first; i < node.last; ++i) {
            const PointMass& s = sources_[static_cast<std::size_t>(i)];
            node.totalMass += s.gm;
            weighted += s.gm * glm::dvec3(s.x, s.y, s.z);
        }
    } else {
        // Three bits of the key choose the eighth: which half in x, y and z.
        const int shift = 3 * (MAX_TREE_DEPTH - 1 - depth);
        const auto eighth = [&](std::uint64_t key) { return static_cast<int>(key >> shift & 7u); };
        glm::dvec3 centres[8];
        node.firstChild = static_cast<int>(nodes_.size());
        for (int from = node.first; from < node.last;) {
            const int q = eighth(keys_[static_cast<std::size_t>(from)]);
            Node child;
            child.size = 0.5 * node.size;
            child.first = from;
            child.last = static_cast<int>(std::partition_point(keys_.begin() + from, keys_.begin() + node.last,
                                                               [&](std::uint64_t key) { return eighth(key) <= q; }) - keys_.begin());
            centres[node.childCount++] = centre + 0.25 * node.size * glm::dvec3(q & 1 ? 1.0 : -1.0, q & 2 ? 1.0 : -1.0, q & 4 ? 1.0 : -1.0);
            from = child.last;
            nodes_.push_back(child);
        }
        for (int i = 0; i < node.childCount; ++i) {
            build(node.firstChild + i, centres[i], depth + 1);
            const Node& child = nodes_[static_cast<std::size_t>(node.firstChild + i)];
            node.totalMass += child.totalMass;
            weighted += child.totalMass * child.centerOfMass;
        }
    }
    node.centerOfMass = weighted / node.totalMass;
    node.offCentre = glm::length(node.centerOfMass - centre);
    nodes_[static_cast<std::size_t>(at)] = node;
}

ForceBlock Octree::Accelerations(int block, double theta, double g, double softeningLength, std::vector<PointMass>& scratch) const {
    ForceBlock out;
    const std::size_t begin = static_cast<std::size_t>(block) * ForceBlock::kSize;
    out.count = static_cast<int>(std::min<std::size_t>(ForceBlock::kSize, positions_.size() - begin));
    glm::dvec3 low = positions_[begin], high = low;
    for (int k = 0; k < out.count; ++k) {
        const glm::dvec3& p = positions_[begin + static_cast<std::size_t>(k)];
        out.x[k] = p.x;
        out.y[k] = p.y;
        out.z[k] = p.z;
        low = glm::min(low, p);
        high = glm::max(high, p);
    }
    if (nodes_.empty()) return out;

    const double openingAngle = std::clamp(theta, 0.0, 1.15);  // above 2 / sqrt(3) a body could accept a cell that contains itself
    scratch.clear();
    int stack[7 * MAX_TREE_DEPTH + 8];  // each level leaves at most seven siblings waiting
    int count = 0;
    stack[count++] = 0;
    while (count > 0) {
        const Node& node = nodes_[static_cast<std::size_t>(stack[--count])];
        // From the nearest point of the block's bounding box, so what is far enough here is so for every body in it.
        const glm::dvec3 nearest = node.centerOfMass - glm::clamp(node.centerOfMass, low, high);
        // size / distance < theta, made stricter where the mass sits off-centre: those cells cause most of the error.
        const double reach = node.size + openingAngle * node.offCentre;
        if (reach * reach < openingAngle * openingAngle * glm::dot(nearest, nearest)) {
            scratch.push_back({node.centerOfMass.x, node.centerOfMass.y, node.centerOfMass.z, g * node.totalMass});
        } else if (node.firstChild < 0) {
            for (int i = node.first; i < node.last; ++i) {
                const PointMass& s = sources_[static_cast<std::size_t>(i)];
                scratch.push_back({s.x, s.y, s.z, g * s.gm});
            }
        } else {
            for (int i = 0; i < node.childCount; ++i) stack[count++] = node.firstChild + i;
        }
    }
    out.Add(scratch.data(), scratch.size(), softeningLength);
    return out;
}

}
