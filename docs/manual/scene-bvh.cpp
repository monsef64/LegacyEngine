// Display-free manual comparison of hierarchical and original sphere culling.
#include "rendering/scene_bvh.hpp"
#include <iostream>
#include <random>
#include <set>
int main() {
    std::mt19937 random(123);
    std::uniform_real_distribution<float> position(-500, 500), radius(0, 12);
    std::vector<SceneBvh::Item> items;
    for (unsigned i = 0; i < 5000; ++i) {
        items.push_back(
            {i, {position(random), position(random), position(random)}, radius(random)});
    }
    SceneBvh bvh;
    std::size_t checks = 0, total = 0;
    for (int step = 0; step < 130; ++step) {
        if (step == 2) {
            items.erase(items.begin() + 5);
        }
        if (step == 3) {
            items.push_back({9999, {0, 0, -5}, 1});
        }
        for (std::size_t i = 0; i < items.size(); i += 10) {
            items[i].center.x += .1f;
        }
        bvh.update(items);
        const Vec3 eye{float(step % 5) * 30, 0, 10};
        const auto vp = multiply(perspective(60 * kPi / 180, 1.6f, .1f, 300.f),
                                 lookAt(eye, eye + Vec3{0, 0, -1}, {0, 1, 0}));
        const ViewFrustum frustum(vp);
        std::set<std::uint64_t> expected, actual;
        for (const auto& item : items) {
            if (frustum.visible(item.center, item.radius)) {
                expected.insert(item.id);
            }
        }
        const auto stats = bvh.query(frustum, [&](auto id) { actual.insert(id); });
        if (expected != actual) {
            return 1;
        }
        checks += stats.leaves;
        total += items.size();
    }
    bvh.update({});
    if (bvh.query(ViewFrustum(transformMatrix({}, Quat{}, {1, 1, 1})), [](auto) {}).leaves) {
        return 1;
    }
    if (checks >= total) {
        return 1;
    }
    std::cout
        << "SCENE_BVH_OK 130 views/refits/rebuilds; membership changes; exact sphere-result parity; leaf_checks="
        << checks << " brute_force_checks=" << total << '\n';
}
