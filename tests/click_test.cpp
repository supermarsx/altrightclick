#include "arc/click.h"

#include <cstdint>
#include <limits>

int main() {
    using arc::click::nearby;
    using arc::click::translate;
    const auto lo = std::numeric_limits<std::int32_t>::min();
    const auto hi = std::numeric_limits<std::int32_t>::max();
    if (!nearby(3, -4, 0, 0, 5) || nearby(4, -4, 0, 0, 5) ||
        !nearby(-8, -8, -8, -8, 0) || nearby(hi, lo, lo, hi, 100) ||
        nearby(0, 0, 0, 0, -1) || nearby(0, 0, 0, 0, 101))
        return 1;
    if (!translate(350, 100, 250, true) || translate(351, 100, 250, true) ||
        translate(100, 100, 250, false) || !translate(2, UINT32_MAX - 2, 5, true))
        return 2;
    return 0;
}
