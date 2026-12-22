#include "cpu_version.h"

using namespace efz::agent;

EFZ_MATRIX_EXPORT const CpuVersion* efz_cpu_rules_v2()
{
    static const CpuVersionV2 api = {
        {
            sizeof(Exchange),
            [](int character, int opponent, int level, uint32_t seed) -> void* {
                return new Neutral(character, opponent, level, seed);
            },
            [](void* cpu) { delete static_cast<Neutral*>(cpu); },
            [](void* cpu) { static_cast<Neutral*>(cpu)->Reset(); },
            nullptr,
        },
        [](void* cpu, const Exchange* e, uint8_t* command) {
            auto* rules = static_cast<Neutral*>(cpu);
            uint8_t input = rules->Step(*e);
            *command = rules->Command();
            return input;
        },
    };
    return &api;
}
