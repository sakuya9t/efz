// What an agent sees of a fight: each player's view, 172 numbers, as the training
// library (port/headless/env.cpp, efz_env_obs_name) gives them and the game gives its
// agents (port/agent/play.cpp). One file for both, so that an agent plays in the game on
// the view it was trained on.
#ifndef EFZ_AGENT_OBSERVE_H
#define EFZ_AGENT_OBSERVE_H

#include <stdint.h>

class CGame;
class CPlayer;
class CScene3;

namespace efz {
namespace agent {

const int kGlobalFeatures = 8;
const int kPlayerFeatures = 32;
const int kObjects = 8; // per player: the active ones nearest the viewer
const int kObjectFeatures = 6;
// The view before the characters' own gauges were in it (168 numbers): what the agent
// files made until round 37 were trained on. The gauges are after it, so its columns are
// where they were; a file of that view plays on (policy.cpp reads its width).
const int kObsDimBefore = kGlobalFeatures + 2 * kPlayerFeatures + 2 * kObjects * kObjectFeatures;
// A character's own gauge as its HUD shows it, per player: what no other number has and
// what changes its moves. Ikumi's: her stocks, and her powered mode's time left.
const int kGaugeFeatures = 2;
const int kObsDim = kObsDimBefore + 2 * kGaugeFeatures;
const int kCharacters = 25;

// Player `viewer`'s view of the fight (0 or 1), self first, into out[kObsDim]. `frame`:
// frames into the match, written as frame / maxFrames (or / 10000 if maxFrames is 0).
void WriteView(float* out, CScene3* fight, CGame* game, int viewer, int frame, int maxFrames);
// The name of feature i ("self_hp", "opp_obj3_x"...); nullptr out of range.
const char* ObservationName(int i);
// The game's character numbers' names (0 "nanase" .. 24 "mizuka"); nullptr out of range.
const char* CharacterName(int c);
// Sleeping Nayuki's HUD level, zero for other characters. Separate
// from the learned policy's observation vector.
int JamLevel(const CPlayer* player);
// The controls `p` played on the frame just run, as CPlayer::ReadInput read them: its
// directions on the screen and its buttons held (or pressed: the CPU presses them
// without holding). The control byte's bits: right 1, left 2, down 4, up 8, A-D 0x10-0x80.
uint8_t ControlsRead(CPlayer* p);

} // namespace agent
} // namespace efz

#endif
