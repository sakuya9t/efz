// EX Nanase's air-to-air pickup from replay 198. Run on the planner's copy
// so hitstop, awakening, spacing and the victim's hurtboxes set the timing.
#ifndef EFZ_AGENT_EXNANASE_AIR_H
#define EFZ_AGENT_EXNANASE_AIR_H

#include <stdint.h>

namespace efz::agent {

struct ExNanaseAirLink {
    int firstB, secondB;
    int jumpFrames = 0;

    static bool Available(const float* view)
    {
        constexpr int action = 18, hits = 30, airActions = 33, character = 34;
        constexpr int seal = 37, airborne = 39, foeAirborne = 71;
        return view[character] == 12 && view[action] == 0xcf &&
               view[hits] * 30 > 0.5f && view[hits] * 30 < 1.5f &&
               view[airborne] && view[foeAirborne] && !view[airActions] && view[seal] < 3;
    }

    // Controls relative to facing. Separate the two j.B presses and
    // the two standing Bs with a release during their startup.
    uint8_t Input(int elapsed, int action, int hits, bool usedAirAction)
    {
        constexpr uint8_t forward = 1, up = 8, a = 16, b = 32, c = 64;
        switch (action) {
        case 0xcf: // j.A
            return hits == 1 && elapsed >= firstB ? b : 0;
        case 0xd0: // j.B
            if (hits == 2 && !usedAirAction)
                return up | forward;
            return hits == 3 ? c : 0;
        case 0x0f: // forward double jump
            return jumpFrames++ >= secondB ? b : 0;
        case 0xd1: // j.C
            return hits == 4 ? forward : 0;
        case 0: // stand
        case 1: // walk
        case 13: // land
            return hits == 4 ? a : 0;
        case 0xc8: // 5A
            return hits == 5 ? b : 0;
        case 0xc9: // near 5B
            return hits == 6 ? b : 0;
        case 0xca: // far 5B
            return hits == 7 ? forward | c : 0;
        default:
            return 0;
        }
    }
};

} // namespace efz::agent
#endif
