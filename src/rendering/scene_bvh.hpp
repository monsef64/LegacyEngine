#pragma once
#include "core/frustum.hpp"
#include <algorithm>
#include <cstdint>
#include <numeric>
#include <vector>

// CPU mesh visibility broad phase. Refit moving bounds in linear time; rebuild
// median splits on membership changes or periodically after bounds move.
class SceneBvh {
  public:
    struct Item {
        std::uint64_t id;
        Vec3 center;
        float radius;
    };
    struct Stats {
        std::size_t nodes = 0, leaves = 0, rejected = 0;
    };

  private:
    struct Node {
        Vec3 low{}, high{};
        int left = -1, right = -1;
        std::size_t first = 0, count = 0;
    };
    std::vector<Item> items_;
    std::vector<std::size_t> order_;
    std::vector<Node> nodes_;
    unsigned refits_ = 0;
    void bounds(Node& node) {
        bool first = true;
        auto add = [&](Vec3 low, Vec3 high) {
            if (first) {
                node.low = low;
                node.high = high;
                first = false;
                return;
            }
            node.low = {std::min(node.low.x, low.x),
                        std::min(node.low.y, low.y),
                        std::min(node.low.z, low.z)};
            node.high = {std::max(node.high.x, high.x),
                         std::max(node.high.y, high.y),
                         std::max(node.high.z, high.z)};
        };
        if (node.left >= 0) {
            add(nodes_[node.left].low, nodes_[node.left].high);
            add(nodes_[node.right].low, nodes_[node.right].high);
        } else {
            for (std::size_t i = node.first; i < node.first + node.count; ++i) {
                const auto& item = items_[order_[i]];
                const auto radius = item.radius + std::max(.001f, std::abs(item.radius) * .00001f);
                const Vec3 extent{radius, radius, radius};
                add(item.center - extent, item.center + extent);
            }
        }
    }
    int build(std::size_t first, std::size_t count) {
        const int id = int(nodes_.size());
        nodes_.push_back({});
        nodes_[id].first = first;
        nodes_[id].count = count;
        bounds(nodes_[id]);
        if (count > 8) {
            const auto size = nodes_[id].high - nodes_[id].low;
            const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
            auto coordinate = [&](std::size_t index) {
                const auto& p = items_[index].center;
                return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
            };
            const auto middle = first + count / 2;
            std::nth_element(order_.begin() + first,
                             order_.begin() + middle,
                             order_.begin() + first + count,
                             [&](auto a, auto b) {
                                 const auto x = coordinate(a), y = coordinate(b);
                                 return x == y ? items_[a].id < items_[b].id : x < y;
                             });
            const int left = build(first, count / 2), right = build(middle, count - count / 2);
            nodes_[id].left = left;
            nodes_[id].right = right;
        }
        return id;
    }
    template <class Fn>
    void
    visit(int id, const ViewFrustum& frustum, const Mat4& identity, Fn& emit, Stats& stats) const {
        const auto& node = nodes_[id];
        ++stats.nodes;
        if (!frustum.visibleBox(
                (node.low + node.high) * .5f, (node.high - node.low) * .5f, identity)) {
            ++stats.rejected;
            return;
        }
        if (node.left >= 0) {
            visit(node.left, frustum, identity, emit, stats);
            visit(node.right, frustum, identity, emit, stats);
        } else {
            for (std::size_t i = node.first; i < node.first + node.count; ++i) {
                ++stats.leaves;
                const auto& item = items_[order_[i]];
                if (frustum.visible(item.center, item.radius)) {
                    emit(item.id);
                }
            }
        }
    }

  public:
    void update(const std::vector<Item>& items) {
        bool rebuild = items.size() != items_.size(), moved = false;
        if (!rebuild) {
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (items[i].id != items_[i].id) {
                    rebuild = true;
                    break;
                }
                const auto delta = items[i].center - items_[i].center;
                moved |= dot(delta, delta) > 0 || items[i].radius != items_[i].radius;
            }
        }
        items_ = items;
        if (!rebuild && !moved) {
            return;
        }
        if (rebuild || ++refits_ >= 120) {
            refits_ = 0;
            nodes_.clear();
            order_.resize(items_.size());
            std::iota(order_.begin(), order_.end(), 0);
            if (!items_.empty()) {
                build(0, items_.size());
            }
        } else {
            for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
                bounds(*it);
            }
        }
    }
    template <class Fn> Stats query(const ViewFrustum& frustum, Fn emit) const {
        Stats stats;
        const auto identity = transformMatrix({}, Quat{}, Vec3{1, 1, 1});
        if (!nodes_.empty()) {
            visit(0, frustum, identity, emit, stats);
        }
        return stats;
    }
};
