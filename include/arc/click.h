#pragma once
#include <cstdint>

namespace arc::click {
// The configured radius is limited to 0..100. Reject large displacements
// before squaring: the full signed coordinate range does not fit in int.
inline bool nearby(std::int32_t x, std::int32_t y, std::int32_t sx, std::int32_t sy, int radius) {
    const std::int64_t dx = static_cast<std::int64_t>(x) - sx;
    const std::int64_t dy = static_cast<std::int64_t>(y) - sy;
    if (radius < 0 || radius > 100 || dx < -radius || dx > radius || dy < -radius || dy > radius)
        return false;
    return dx * dx + dy * dy <= radius * radius;
}

inline bool translate(std::uint32_t now, std::uint32_t start, unsigned int limit, bool within_radius) {
    return within_radius && now - start <= limit;
}
}  // namespace arc::click
