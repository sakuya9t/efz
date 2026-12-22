#include "cpu_version.h"

using namespace efz::agent;

EFZ_MATRIX_EXPORT const CpuVersion* efz_cpu_rules_v1()
{
    static const CpuVersion api = {
        sizeof(Exchange),
        [](int character, int opponent, int level, uint32_t seed) -> void* {
            return new Neutral(character, opponent, level, seed);
        },
        [](void* cpu) { delete static_cast<Neutral*>(cpu); },
        [](void* cpu) { static_cast<Neutral*>(cpu)->Reset(); },
        [](void* cpu, const Exchange* e) { return static_cast<Neutral*>(cpu)->Step(*e); },
    };
    return &api;
}
