#pragma once
#include "core/math.hpp"
#include "project/json_io.hpp"
#include <array>
#include <cmath>

struct Wind {
    bool enabled = true;
    float directionX = 1, directionZ = .3f, strength = 1, speed = 1, frequency = .25f,
          turbulence = .35f, grassStrength = .08f, treeStrength = .035f;
    struct Field {
        const char* name;
        float Wind::* member;
        float low, high;
    };
    inline static constexpr std::array<Field, 8> fields{
        {{"directionX", &Wind::directionX, -1, 1},
         {"directionZ", &Wind::directionZ, -1, 1},
         {"strength", &Wind::strength, 0, 10},
         {"speed", &Wind::speed, 0, 20},
         {"frequency", &Wind::frequency, .001f, 10},
         {"turbulence", &Wind::turbulence, 0, 1},
         {"grassStrength", &Wind::grassStrength, 0, 2},
         {"treeStrength", &Wind::treeStrength, 0, 1}}};
    bool valid() const {
        for (const auto& field : fields) {
            const auto v = this->*field.member;
            if (!std::isfinite(v) || v < field.low || v > field.high) {
                return false;
            }
        }
        return true;
    }
};
namespace Winds {
inline Json settings(const Wind& wind) {
    Json result = {{"enabled", wind.enabled}};
    for (const auto& f : Wind::fields) {
        result[f.name] = wind.*f.member;
    }
    return result;
}
inline Wind parse(const Json& json) {
    Wind wind;
    wind.enabled = json.value("enabled", true);
    for (const auto& f : Wind::fields) {
        wind.*f.member = json.value(f.name, wind.*f.member);
    }
    if (!wind.valid()) {
        throw std::runtime_error("Invalid Wind settings");
    }
    return wind;
}
} // namespace Winds
