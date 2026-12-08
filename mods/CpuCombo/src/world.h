// The fight of efz.exe 4.02 as the routes' planner plays it (port/agent/routes.h's
// World): the original game's own fight, copied and written back as EfzRevival's save
// states and rollback do, and run a frame at a time by the game's own CScene3::Update.
//
// While the planner works (Enter to Leave) the frames it runs must leave nothing behind
// but the memory it writes back: the swaps make the fight's drawing, its keys (Esc, the
// F keys, EfzRevival's practice keys), its sounds and music return at once, give the
// players' controls the plan's inputs (CPlayer::ReadInput's call of CInput::GetInput is
// the mod's already), take EfzRevival's hit-box hook out of CheckHits and give rand a
// generator of the plan's own, so that the game's (or EfzRevival's) is not drawn from.
// The copies' generator starts from the CRT's seed, which is the game's own without
// EfzRevival.
#ifndef CPUCOMBO_WORLD_H
#define CPUCOMBO_WORLD_H

#include <stdint.h>
#include <vector>

#include "agent/routes.h"
#include "patch.h"

class CGame;
class CPlayer;
class CScene3;

namespace cpucombo {

// The game's objects, as they are now (null before they exist).
CGame* Game();
CScene3* Fight();
int SceneId();

class ModWorld : public efz::agent::World {
public:
    ModWorld();
    // A fight begins: copies of another are no good in it.
    void NewFight() { fight_++; }
    bool Planning() const { return planning_; }
    // The plan's controls for player `p` (0 or 1), while it plans.
    uint8_t PlanInput(int p) const { return p >= 0 && p < 2 ? input_[p] : 0; }

    void Enter() override;
    void Leave() override;
    // Planning given up on part way (an error thrown out of it): the real fight, as it was
    // at Enter, loaded back, and Leave.
    void Abort();
    void Save(efz::agent::Snapshot* s) override;
    bool Load(const efz::agent::Snapshot& s) override;
    bool Step(const uint8_t input[2]) override;
    void View(int side, float* out) override;
    int Facing(int p) override;
    int Hp(int p) override;
    int ComboHits(int p) override;
    uint8_t Read(int p) override;
    bool Over() override;

    // The check (CpuCombo.ini's [Debug] Check): what of efz.exe's own data a plan's
    // frames changed and left changed (the bytes of its .data and .bss sections that
    // differ after Leave from before Enter, but the frame timer thread's two), counted; a
    // few are logged.
    void SetCheck(bool on);
    long Checked() const { return checked_; }
    long Leaks() const { return leaks_; }

private:
    void Regions(std::vector<efz::agent::Snapshot::Region>* out);

    uint32_t fight_ = 1;
    bool planning_ = false;
    uint8_t input_[2] = {0, 0};
    std::vector<Swap> swaps_;
    std::vector<efz::agent::Snapshot::Region> check_;
    efz::agent::Snapshot rescue_; // the fight at Enter
    unsigned short cw_ = 0;

    bool checking_ = false;
    uintptr_t dataStart_ = 0, dataEnd_ = 0;
    std::vector<char> before_;
    long checked_ = 0, leaks_ = 0;
};

// The copies' rand (a jump to it goes over efz.exe's while the planner works).
extern "C" int __cdecl CpuComboPlanRand();

} // namespace cpucombo

#endif
