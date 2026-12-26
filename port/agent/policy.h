// A trained agent in the game: its network, read from an agent file that
// python/examples/export_agent.py writes from a model.zip and its config.json (or from a
// pack: everything the agent plays with, in the one file), and an agent playing one side
// as efz_env.agent.Agent plays in python/examples/play.py.
//
// The file (.efzagent, little-endian):
//   "EFZAGENT", uint32 format (2; 1 is still read)
//   uint32 size, then that many bytes of text: "key=value" lines
//   uint32 count, then that many tensors: uint16 name size, the name, uint8 type (0
//     float32, 1 int32, 2 uint8), uint8 dimensions, uint32 each, the values
//
// What the agent is made of, its modules, each of a version (format 2's key modules, e.g.
// "policy:1,routes:1,chooser:1"; format 1: the policy, and its routes if it has them). A
// game refuses a file with a module, or a version of one, it doesn't play, and says which:
//
// policy:1, the network: the actor of Stable-Baselines3's ActorCriticPolicy. Keys name,
//   character, frame_skip, history, delay, width, actions, table, features, activation,
//   layers, the feature columns below. Its features (features=efz: python/efz_env/
//   policy.py's EfzFeatures, the continuous columns scaled and the actions and characters
//   embedded; features=flat: the view as it is), `layers` hidden layers (pi.K.weight,
//   pi.K.bias) each followed by the activation, and the action layer (action.weight,
//   action.bias), whose softmax is the policy.
// routes:1, its combos from a library of people's (routes.h). Keys routes (their count),
//   route_per_start, route_limit, route_by_victim, route_victims (character numbers,
//   comma-separated; none: all), route_replan (plan again at each new move's hit),
//   route_pool (the planner's pool's entries; 0: the routes themselves), route_source;
//   tensors routes.starter and routes.opponent (int32, a route each: the action that hit,
//   the character it was landed on or -1), routes.offset (int32, count + 1: where each
//   route's actions begin in routes.actions), routes.actions (uint8); with a pool,
//   routes.pool.route, routes.pool.at, routes.pool.starter (int32, an entry each: a
//   route's actions from its step `at` on, joined where move `starter` hit in it; each
//   starter's entries in the order the planner takes them).
// chooser:1, a network saying from the agent's view at its hit what each route would
//   deal and what its own play would (runs/human-ayu/combo_net.py's chooser), played when
//   a combo's first plan isn't ready in time. Keys chooser_features, chooser_activation,
//   chooser_layers, chooser_per_start, chooser_margin; tensors as the policy's under
//   "chooser.": chooser.features.*, chooser.layer.K.*, chooser.out.* (routes + 1 outputs,
//   in thousands of HP).
//
// okiplan:1, its okizeme planned from a library of people's (mix.h, which has its keys and
//   tensors). okiplan:2: with oki_sight (the riser guards by sight) or oki_bait (a
//   reversal waited out is worth its punish), which a game of the first version would
//   read past: a file that uses either says 2.
//   okiplan:3: with oki_out (a cornered riser's jump answer goes forward, over the
//   agent: the way out of a corner), read past the same way: a file that uses it says 3.
// pressplan:1, its pressure after a guarded move planned from another (mix.h's Press).
//   pressplan:2: with press_sight.
// airthrow:1, an air throw of an opponent that recovers in the air out of its combo, when
//   one catches inside the recovery (mix.h's Catch; key air_near).
// rise:1, its own rising guarded by sight when it sees the attacker on it (Rise, below;
//   keys rise_prior, rise_meaty, rise_low, rise_high, rise_near, rise_fly, rise_decay).
// risk:1, a raw special of its own play let out or stopped at its input by how that move
//   has paid in the match (Risk, below; keys risk_prior, risk_temperature, risk_window,
//   risk_look, risk_look_down, risk_decay, risk_ahead, and risk_moves: "0x105:-131,0xfc:-326,...",
//   each move's action and its prior, HP a use).
//
// Keys of no module say where the file came from (version, source.*, exporter, exported,
// dropped): the menus show the version, the log the rest. A file may also carry what a game
// doesn't play and reads past: its training part (key train, keys and tensors train.*:
// the model's critic and settings, python/efz_env/export.py's unpack_agent makes the model
// to train further from them) and the routes' record for the planner in Python (tensors
// routes.damage, routes.kept, routes.marks, routes.marks.offset).
#ifndef EFZ_AGENT_POLICY_H
#define EFZ_AGENT_POLICY_H

#include <stdint.h>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "agent/mix.h"

namespace efz {
namespace agent {

class Planner;

// A network of the file: its features, hidden layers each followed by the activation,
// an output layer.
struct Net {
    struct Dense {
        int in = 0, out = 0;
        std::vector<float> weight; // [out][in]
        std::vector<float> bias;
    };
    bool Empty() const { return out.out == 0; }
    int Outputs() const { return out.out; }
    // The outputs for a view (the agent's: its view, then its input history).
    void Forward(const float* view, float* outputs) const;

    int width = 0;
    int view = 0; // the view's numbers it was trained on (kObsDim, or kObsDimBefore)
    bool efzFeatures = false;
    bool tanh = false;
    // EfzFeatures
    int selfAction = 18, oppAction = 50, selfChar = 34, oppChar = 66;
    int actionVocab = 1024, characters = 25;
    std::vector<int32_t> cont;
    std::vector<float> mean, scale;
    int actionDim = 0, charDim = 0;
    std::vector<float> action, ownAction, chr;
    std::vector<Dense> layers;
    Dense out;
};

// People's combos the agent plays at its hits (routes.h), as action sequences.
struct Routes {
    struct Route {
        int starter = 0;   // the action (pattern) of the move that hit
        int opponent = -1; // the character it was landed on
        uint32_t begin = 0, size = 0; // its actions in `actions`
    };
    // What the planner tries: a route from its step `at` on (0: the whole of it; else
    // where a later move of it first hit, joined there at a plan made on that move).
    struct Entry {
        int route = 0;
        int at = 0;
    };
    std::vector<Route> list;               // as the library had them (by damage)
    std::map<int, std::vector<int>> byStarter; // indices into list
    std::vector<Entry> pool;
    // routes:2 stores the recorded situation when the continuation starts, one row
    // per pool entry. contextKeep slots retain the original damage/victim ordering.
    static constexpr int kContextWidth = 15;
    std::vector<float> context;
    int contextKeep = 0;
    std::map<int, std::vector<int>> poolByStarter; // indices into pool, in order
    std::vector<uint8_t> actions;
    int perStart = 12;     // routes tried at a hit
    int limit = 900;       // frames a copy is played for at most
    bool byVictim = false; // a library kept per victim: those landed on the opponent first
    bool replan = false;   // a plan again at each new move's hit
    int ending = 0;        // the HP a knockdown at a combo's end is worth over any other
                           // end (0: damage alone); with it the copies' victim recovers
                           // in the air as soon as it can (redteam.Planner's ending)
    // confirm (route_confirm; 0: the agent's delay): the steps after its hit at which a
    // plan's route begins. Fewer than its delay is a combo confirmed before it has seen
    // the hit: not a person's, and not for an agent that is to play as one. It is for
    // the opponents an agent trains and is measured against, whose own play in the
    // steps before a route begins does not carry people's combos (an exploiter's route
    // was usable at a third of its hits with its 14 steps, round 21's plan), so that
    // they combo as their characters' players do.
    int confirm = 0;
    std::vector<int> victims; // the characters planned against (empty: all)
    std::string source;
    bool Empty() const { return list.empty(); }
};

// The chooser (format's chooser:1).
struct Chooser {
    Net net;
    int perStart = 12;     // routes it chooses among
    float margin = 200;    // HP a route must promise beyond its own play's
    bool Empty() const { return net.Empty(); }
};

// Its own rising (format's rise:1; runs/human-ayu/rise.py's guard by sight). A rising on
// which the agent sees the attacker on it (while it sees itself down: the attacker in a
// move of its own, or in the air within `fly` pixels, or nearer than `near`: 0, off) is
// guarded through with a probability read from the match: the share of the risings it
// has seen at which the attacker was in a move of its own as the agent saw itself up,
// over a prior (`meaty`, counting as `prior` risings); none at the rate `low`, all at
// `high`, in a line between. A rising guarded through: while it sees itself down, a
// standing guard while it sees the attacker in the air, else its own play's guard, else
// a crouching one. The counts are kept from match to match, scaled by `decay` (the same
// opponent next).
struct Rise {
    bool on = false;
    float prior = 2, meaty = 0.56f, low = 0.3f, high = 0.6f;
    float near = 0, fly = 200, decay = 0.7f;
    int stand = -1, crouch = -1; // the actions of a standing and a crouching guard
    // land: under an attacker it sees in the air, the standing guard only until its
    // landing has passed, predicted from its height and fall as seen (StepsToLand); then
    // the crouching one. An empty jump lands and a low follows 4 steps or more after
    // (the user's, 19 November: "often hit by lower hit, especially when opponent
    // approach in air but hit low"): seen `delay` steps late, the landing is past before
    // the view shows it. sight: the steps late the guard's height is chosen from (0: the
    // agent's delay; fewer: this one reaction faster, within a person's: the user, 19
    // November, "the best competitive players' reaction times are 120-170ms").
    bool land = false;
    int sight = 0;
    // hold (steps; 0: off): a rising guarded through goes on guarding by sight after it
    // sees itself up, for at most that many steps, while the attacker goes on (in a move
    // of its own, or in the air within `fly`): until it has seen `gap` steps without
    // that, itself hit or down, or the round over. Without it the guard ends as it sees
    // itself up, `delay` steps after it is: the user's games of 21 November, half of
    // what it lost on its rising 12 to 32 steps after it was up (rise.py's hold).
    int hold = 0, gap = 8;
    // recoil (steps; 0: off): the answer to a recoil guard. When it sees its opponent
    // enter a recoil guard within recoilNear pixels while it sees itself in a move of
    // its own, its inputs are the module's for at most that many steps: nothing held
    // (`idle`) until recoilPress steps after the recoil guard (which it sees `delay`
    // steps after it; at least one step), then the guard by sight: until it sees itself
    // hit or down, the round over, or the opponent free on the ground for recoilGap
    // steps; a guard of its own that it sees touched starts the count again (the guard
    // goes on through the opponent's string; recoilLet: its own play's again from there). The timing is the game's (rise.py has the
    // measurements): no counter lands before 23 steps after a recoil guard, a back
    // press from neutral makes the guards of the next 9 steps recoil guards, and the
    // player whose move was recoil-guarded can recoil-guard the counter from its
    // move's recovery, where it has no plain guard.
    // recoilClear: the answer's second step presses A (pressA; press2A where the move it
    // saw recoil-guarded was 2A) when that move was a ground normal: the game keeps the
    // last button pressed during a move and plays it as the freeze ends (a chain it
    // pressed before it saw the recoil guard, which ends the recoil counter); a later
    // press takes its place, and an A does not chain from a normal of its stance. Only
    // when its last recoilSteady inputs all hold one direction (an A after 236 is 236A).
    int recoil = 0, recoilGap = 8, recoilPress = 22, idle = -1;
    bool recoilClear = true, recoilLet = false;
    int recoilSteady = 12;
    // Whether a recoil guard is answered, read from the match as the rising's guard is:
    // the share of this opponent's recoil guards of its moves after which it saw the
    // opponent in a move of its own (or itself hit) within recoilSoon steps, over a prior
    // (recoilCounter, counting as recoilPrior of them); none answered at recoilLow, all
    // at recoilHigh. An opponent whose recoil guards carry no threat is pressed on.
    float recoilPrior = 2, recoilCounter = 0.6f, recoilLow = 0.3f, recoilHigh = 0.6f;
    int recoilSoon = 34;
    // punish: what follows its own recoil guard (rise_recoil_punish: control bytes, as
    // actions here; empty: nothing). When it sees itself in a recoil guard on the ground
    // with the opponent in a move of its own on the ground within punishNear pixels, the
    // guard goes on and then these are played so that the last lands punishAt steps
    // after its recoil guard: the first step the game takes a move out of the pose. For
    // Ayu 623B: a normal pressed there is hit by the opponent's kept chain (rise.py).
    std::vector<int> punish;
    float punishNear = 48;
    int punishAt = 22;
    int pressA = -1, press2A = -1;
    float recoilNear = 240;
    // press (steps; 0: off): the guard under pressure (rise.py has the measurements: the
    // league's opponents do not hold the agent in a guard, a person does, and three
    // quarters of what it lost under the user's pressure it lost out of its guard). A
    // string (a guard of its own on the ground that it sees touched, none seen in the
    // `press` steps before) is drawn for once: one that is held is guarded on by sight
    // from the first view of the guard until `press` steps after the last it sees: until
    // it sees itself hit or down, the opponent hit or down, the round over, or the
    // opponent further than pressNear pixels for pressGap steps. Whether a string is
    // held is read from the match: the share of its exits (a move of its own, or itself
    // in the air, seen within pressExit steps of a guard in a string not held) after
    // which it saw itself hit within pressSoon steps (caught), less those after which it
    // saw the opponent hit first (won), an exit, over a prior (pressLost, counting as
    // pressPrior exits); less the share of its held strings in which it saw itself hit
    // or thrown, over a prior (pressOpen, as pressPrior held strings): none held where
    // that difference is pressLow, all at pressHigh, and never more than 1 - pressFree
    // of them (a held string has no exit to read: the first build, with no share kept
    // free and a prior that held three in four, held 51 of 52 against the user).
    int press = 0, pressGap = 8, pressExit = 30, pressSoon = 50;
    float pressNear = 200, pressPrior = 4, pressLost = 0.1f, pressLow = -0.05f, pressHigh = 0.15f;
    float pressOpen = 0.15f, pressFree = 0.34f;
};

// The steps until a player in the air lands, from its height and fall in a view
// (opp_y, opp_vy) and its fall a step before (vyBefore): the game's arithmetic as fitted
// on 1,888 flights of the user's (y a step: 2.478 vy + 2.037 g; g the fall's gain a
// step, 0.09 where the two views do not give one). Within 2 steps of the landing in 94%
// of the flights that do not change course afterwards, seen 11 steps before.
int StepsToLand(float y, float vy, float vyBefore);

// Its raw specials (format's risk:1; runs/human-ayu/risk.py). A step that is its own
// play's and presses a button, the agent not seeing its opponent in a hit reaction: the
// press is tried on the game as it is (Player::SetRisk's World), the opponent pressing
// nothing: the press, then nothing, for `look` frames (lookDown while the agent is down:
// a reversal's button is read while it rises). If that starts (an action it was not in)
// one of `moves`, the move's account decides: its worth the mean HP swing (the
// opponent's HP lost less its own over `window` steps after the press, as the agent sees
// it) of the times it was let out in this match, over its prior (`worth`, counting as
// `prior` uses); with the probability 1 / (1 + exp(worth / temperature)) the action's
// button is left out. The accounts are kept from match to match, scaled by `decay`.
// ahead: the inputs of its own play that a planner chooses ahead (for the frames between a
// contact and its seeing it) are drawn for as they are played, as any step of its own
// play is: whatever the contact was, which it has not seen (a plan made from an input
// that is then left out finds the game elsewhere and is dropped).
struct Risk {
    bool on = false;
    float prior = 4, temperature = 75, decay = 0.7f;
    int window = 180, look = 10, lookDown = 50;
    bool ahead = false; // its own play's inputs chosen ahead (a planner's lead-in) drawn for too
    std::vector<int> moves;   // the moves with an account (their actions)
    std::vector<float> worth; // ... and each's prior, HP a use
    std::vector<int> plain;   // per action, the action of the same direction with no button
    // jump (risk_jump: the account's starting worth, HP a jump; absent: no account): the
    // jump at the opponent by how it has paid in the match, as a raw special is (risk.py:
    // against the user a forward jump was worth +131 to +552 HP in the matches the agent
    // won and -239 to +12 in those it lost, 19 to 35 a match). Its own play's action up
    // and forward, itself free on the ground, the opponent within jumpNear pixels and not
    // in a hit reaction it has seen: the HP swing over jumpWindow steps after one let out
    // is its account's, over the prior (jumpWorth, counting as jumpPrior jumps); stopped
    // with the probability 1 / (1 + exp(worth / jumpTemperature)), the action then the
    // same buttons with forward alone (`ground`). jumpHold: the steps a stop lasts (every
    // jump at the opponent in them is stopped without a new draw; 0: the same press only,
    // and a jump asked for again 13 steps later is drawn anew, which stopped half of the
    // draws and took one jump in twenty out of the match).
    bool jump = false;
    float jumpWorth = 0, jumpPrior = 6, jumpTemperature = 100, jumpNear = 400;
    int jumpWindow = 130, jumpHold = 0;
    std::vector<int> ground;
};

// What its raw specials did: presses that would start a move with an account (drawn
// for), those stopped and let out, and of the ones let out the moves it then saw.
struct RiskStats {
    int seen = 0, stopped = 0, let = 0, came = 0;
    int jumps = 0, jumpsStopped = 0, jumpsLet = 0, jumpsCame = 0; // the same of its jumps (Risk::jump)
};

// Its reactions (format's react:1): three things a person does by sight, or by how the
// match has gone, that its own play does not. Each is its own key; the file names those
// it has.
//
// recover (react_recover): its air recoveries near the opponent, by how the two ways out
// of a fall have gone in this match. A recovery has no invulnerability and starts the
// opponent's damage scaling again: caught on its first frames it costs a new combo (the
// tester's corner loop of 30 November: four recoveries, each caught 1 to 11 frames in,
// 9576 HP), where the fall it replaces is a knockdown and the opponent's okizeme. Which
// costs less is the opponent's doing, so both are counted: a fall (the air hit reaction
// it sees itself in) with the opponent seen within recoverNear pixels is drawn for once,
// and stopped (no button until it sees itself out of the reaction) with the probability
// 1 / (1 + exp((recovered - stopped) / recoverTemperature)). recovered, stopped: the mean
// HP swing (the opponent's HP lost less its own, as it sees them, over recoverWindow
// steps that are its own to play: not in a hit reaction, down, rising or thrown) after the near recoveries it let out, from the recovery's first frame, and
// after the falls it stopped, from the first frame it could have recovered on (untech
// 0); each over a prior counting as recoverPrior falls, recoverWorth for a recovery and
// recoverBase for a fall stopped (below it: its own play recovers, and is right to
// against most). A fall is followed until its window is over or the next one's begins;
// while it is, one it has been hit in before hitting anything counts already, as
// recoverCaught HP lost at least (the loop's next fall is drawn for knowing it). A round
// that ends in it ends it: the KO's frames are not the agent's to play, so the loser's
// HP are counted whole when the next round's first frame shows who won. The account is
// kept from match to match, scaled by recoverDecay.
//
// high (react_high: "character:move,move;..."): the opponent's moves that only a standing
// guard stops, guarded standing by sight. Seen (as its rising's guard sees: Rise::sight
// steps late) in one of them on the ground, a guard of its own play's (back or down-back
// and no button) is the standing one, and its rising's guard stands (Rise's stood only
// under an attacker in the air: the tester's "always hit by on-ground overheads", Ikumi's
// 66C, Nagamori's 6B, Mishio's 623B, 19 to 23 frames each).
//
// grab (react_grab): EX Nanase's command grab, the one combo a press gets out of. While
// she holds the opponent the game reads its first press (on the hold's sprite frame 2):
// C escapes her A follow-up, B her B follow-up, and each follow-up that has one after it
// reads a first press again the same way (src/exnanase_states.cpp). Seeing the hold or
// such a follow-up, it guesses for that state anew: one of the two buttons, pressed
// every other step a few times and then nothing (so that the next state's first press
// is the next guess's), B with the share of her B choices after that state it has seen
// in the match (one of each counted before any; an escape counts as the choice its
// button answers).
struct React {
    bool on = false;
    std::vector<int> plain;  // per action, the action of the same direction with no button
    std::vector<int> byBits; // per control byte, its action (-1: none)
    bool recover = false;
    float recoverNear = 130, recoverPrior = 2, recoverWorth = 0, recoverBase = -400;
    float recoverTemperature = 200, recoverDecay = 0.7f, recoverCaught = 1500;
    int recoverWindow = 240;
    bool high = false;
    std::vector<std::vector<int>> highMoves; // per character number
    int stand = -1;
    bool grab = false;
    int pressB = -1, pressC = -1, idle = -1;
};

// What its reactions did: falls near the opponent drawn for, stopped, the recoveries followed and of them those it was hit after
// before it hit, the falls stopped that were followed; steps guarded standing against a
// move seen; grabs seen, escaped.
struct ReactStats {
    int falls = 0, fallsStopped = 0, recoveries = 0, recoveriesCaught = 0, stops = 0;
    int highSteps = 0;
    int grabs = 0, grabEscapes = 0, grabB = 0;
};

// Its way in (format's approach:1): against the characters named (approach_against:
// "character:move,move;character"), the ground between it and an opponent that keeps it
// out with shots, walked. Its own play against such an opponent stands at range in guard
// and loses on chip (docs/ikumi.md: the league's Kano, one match won of 156). From `far`
// pixels or more, free on the ground on a step of its own play (no plan's inputs under
// way) and the opponent seen in no hit reaction, it walks
// forward; holds a guard (standing, or crouching with `crouch`) while a shot it sees
// should be within `guard` pixels of it by now (its place in the late view carried on by
// its speed, less the agent's own steps since; one standing still counts within `still`
// pixels) or while the opponent
// is seen in one of the moves named within `range` pixels: a shot let go in front of it
// covers most of the way in the frames before it is seen, and the move that sends it is
// seen from its start. Within `reach` pixels it presses down + B, three presses, and its
// own play goes on; a hit on it, its own hit seen, a jump, a round's end or `until` steps
// end the walk too, and the next begins `rest` steps later at the soonest. The opponent,
// the shots and its own hit are read from what it sees (delay steps late): the three
// presses are played out whether the first has hit or not. Its own place, and whether it
// is free to act, are the game's as it is.
struct Approach {
    bool on = false;
    std::vector<char> against;           // per character number
    std::vector<std::vector<int>> moves; // per character number: the moves that send shots
    float far = 150, guard = 75, reach = 85, range = 200, still = 80;
    int until = 400, rest = 60;
    bool crouch = false;
    int forward = -1, back = -1, low = -1, down = -1, hit = -1; // the actions it plays
};

// What its way in did: walks begun, those that came to the press, those it was hit in,
// and the steps played.
struct ApproachStats {
    int begun = 0, pressed = 0, hit = 0, steps = 0, guarded = 0;
};

// What its risings did: the knockdowns it saw, those the attacker was on, of them the
// ones guarded through, the steps it held a guard for and of them the standing ones.
struct RiseStats {
    int knockdowns = 0, met = 0, guarded = 0, steps = 0, stood = 0;
    int landed = 0; // steps crouching under an attacker still seen in the air (Rise::land)
    int held = 0;   // steps guarded on after it saw itself up (Rise::hold)
    int recoils = 0, recoilSteps = 0; // its moves seen recoil-guarded, and the steps answered (Rise::recoil)
    int recoilCleared = 0;            // ... and the presses that took a kept chain's place
    int recoilAnswered = 0;           // the recoil guards it answered (recoils: all it saw)
    int recoilPunished = 0;           // its own recoil guards followed by Rise::punish
    // Rise::press: the strings it saw, those held, the steps guarded on, the exits it
    // saw (out of strings not held) and of them the ones caught and the ones that won
    int strings = 0, stringsHeld = 0, pressSteps = 0, exits = 0, exitsCaught = 0, exitsWon = 0;
    int holdsOpened = 0; // the held strings it was hit or thrown in
};

class Policy {
public:
    // Reads an agent file; false with *error saying why.
    bool Load(const char* path, std::string* error);
    // The same from the file's bytes.
    bool Parse(const unsigned char* data, size_t size, std::string* error);
    // An agent file's name, character and version from its header alone (for a list of
    // them).
    static bool Peek(const char* path, std::string* name, int* character, std::string* version,
                     std::string* error);

    // The numbers the network takes: the player's view (kObsDim, the key `view`;
    // kObsDimBefore for a file with none, made before the characters' gauges were in
    // it: View()), then `history` steps
    // of its own inputs (6 each), cut to this many.
    int Width() const { return width_; }
    int View() const { return view_; }
    int Actions() const { return (int)table.size(); }
    // The log-probability of each action (Actions() of them) for a view of Width().
    void LogProbs(const float* view, float* out) const;
    // The chooser's pick for an input of Width() (the agent's on the frame it sees its hit
    // of `starter`), its routes played from `offset`: a route (an index into
    // routes.list), or -1 for its own play. values: what it says each route and its own
    // play (the last) would deal, in HP (routes.list.size() + 1).
    int Choose(const float* in, int starter, int offset, std::vector<float>* values) const;

    std::string name;   // what the menus show
    int character = -1; // the character it was trained to play (0-24), -1 any
    int frameSkip = 1;  // frames each decision is held for
    int history = 0;    // steps of its own inputs it sees
    int delay = 0;      // steps late it sees the game (its reaction time)
    std::vector<uint8_t> table; // per action, the control byte (forward/back relative)
    Routes routes;      // its combos' routes; empty: it plays its own
    Chooser chooser;    // its routes' chooser; empty: none
    Mix mix;            // its planned okizeme's library (mix.h); empty: none
    Press press;        // its planned pressure's (mix.h); empty: none
    Catch air;          // its catch of an air recovery (mix.h); off: none
    Rise rise;          // its own rising guarded by sight; off: none
    Risk risk;          // its raw specials by their accounts; off: none
    React react;        // its reactions; off: none
    Approach approach;  // its way in against the characters named; off: none
    int format = 0;
    std::string modules; // as "policy:1,routes:1"
    std::string version; // the version it was exported as (empty: none given)
    std::map<std::string, std::string> about; // where it came from: source.*, exporter...

private:
    int width_ = 0;
    int view_ = 0;
    Net net_;
};

// What an agent's routes did: plans made (and of those, a route chosen), plans dropped
// and why, of all those asked the ones asked at a later move's hit of a combo (again), the
// routes the chooser played for first plans late, the time planning took and the time the
// game waited for a plan.
struct RouteStats {
    int plans = 0, routes = 0, again = 0;
    int late = 0, elsewhere = 0, over = 0, own = 0, apart = 0;
    int chooser = 0;
    int settled = 0; // plans not done when due, chosen from the options played by then
    double planMs = 0, planMsMost = 0, waitedMs = 0, waitedMsMost = 0;
    int dropped() const { return late + elsewhere + over + own + apart; }
};

// What an agent's planned okizeme did: plans asked for (a knockdown each), made, and of
// those the ones that drew an option of the library or the wait (played) and not its own
// play; plans dropped and why (late; the game elsewhere than planned from; nothing to
// plan: the opponent up too soon; the fight over); what was drawn, by kind (the library's
// kinds, then the wait and its own play); the time planning took and the game waited.
struct OkiStats {
    int asked = 0, plans = 0, played = 0;
    int late = 0, elsewhere = 0, nothing = 0, apart = 0;
    int settled = 0; // the okizeme's: plans not done when due, chosen from the options played
    std::vector<int> drawn;
    double planMs = 0, planMsMost = 0, waitedMs = 0, waitedMsMost = 0;
    long frames = 0;
};

// An agent playing one side of a match: each frame, the view of its player and whether
// the controls do anything (no intro, no KO, no pause), and it gives that frame's control
// byte (forward/back relative to where the player faces), as play.py's HumanMatch runs
// it: a decision on a frame the controls do something, held for frameSkip frames, the
// game seen `delay` decisions late, its own last `history` inputs seen at once; nothing
// pressed while the controls do nothing.
//
// With a planner (SetPlanner: the agent file's routes), its combos are played as
// play.py --assist plays them (runs/human-ayu/combo_support.py's LiveRoutes): at the
// frame its hit lands it chooses its inputs for the `delay` frames until it sees the hit
// (from what it has seen already), the planner tries the routes from where those leave
// the game, and once it sees the hit it plays the route chosen, if the game is where the
// plan expected and the combo goes on. With routes.replan, again at each new move's hit
// of the combo: the rest of the route it is on one of the options, and its inputs until
// it sees that hit that route's. A combo's first plan not ready in time: the chooser's
// pick, if the file has one, else its own play; a later plan's: on with the route.
class Player {
public:
    Player(const Policy* policy, uint64_t seed);
    // A new match (or fight): no inputs yet, the next view seen as the delay's whole
    // past, no plan, its routes' stats from 0.
    void Reset();
    // This frame's control byte. deterministic: the likeliest action instead of a draw.
    uint8_t Step(const float* view, bool actionable, bool deterministic = false);
    // The action of the last decision (-1 before the first).
    int LastAction() const { return last_; }
    // The controls its player read on the frame just run (relative to where it faces),
    // when they were not the ones it gave: the game's CPU had the side (the CPU with
    // combos, play.cpp). Its input history then holds those, as evaluate.py's agent
    // observes the game's input, in place of what it chose. Nothing after a step it gave
    // nothing on (not actionable, or a held decision).
    void Played(uint8_t controls);
    const Policy* policy() const { return policy_; }

    // Its combos from the routes, planned by `planner` for player `side` (nullptr: its
    // own). patienceMs: how long a frame waits for a combo's first plan not done when the
    // agent sees its hit (< 0: until it is done), before the agent plays on without it;
    // againMs: the same for a later plan of the combo.
    void SetPlanner(Planner* planner, int side, double patienceMs, double againMs = 8);
    void SetCpuPlanner(Planner* planner, int side, int level, bool realtime);
    // A plan not done when it is due: chosen from the options played by then
    // (Planner::Settle; the default), or dropped whole (false: as before 19 November).
    void SetSettle(bool on) { settle_ = on; }
    const RouteStats& Stats() const { return stats_; }
    bool Planning() const { return planner_ != nullptr; }

    // Its okizeme planned by `mix` for player `side` (nullptr: its own), as
    // runs/human-ayu/okiplan.py's module plays it: at its opponent's knockdown it chooses
    // its inputs for the `delay` frames until it sees the knockdown, the planner tries the
    // library's okizeme from where those leave the fight, and once it sees the knockdown
    // it plays the one drawn, until its inputs end, it sees itself hit, or a route takes
    // over (a hit of the okizeme's: the routes plan from it, the rest of the okizeme one
    // of their options). The answers' shares are its counts of this opponent (Counts),
    // kept from match to match, older ones counting for less.
    void SetMix(MixPlanner* mix, int side, double patienceMs);
    const OkiStats& Oki() const { return oki_; }
    // Its planned pressure's (the same counts: a guarded move each; played: a plan that
    // drew something other than its own play). With a pressure library the same planner
    // also plans from each move of the agent's that touches the opponent's guard
    // (pressplan.py's live plan): its inputs for the `delay` frames until it sees the
    // guard chosen at once, then a crouching guard until it is free, then the follow-up
    // drawn.
    const OkiStats& Pressure() const { return press_; }
    // Its catches' (the module airthrow:1): asked, the opponent's air recoveries out of
    // its combos planned from, on the frame they begin (its inputs for the `delay` frames
    // until it sees one chosen at once); plans and played, those with an air throw that
    // catches inside the recovery, played when it sees the recovery; nothing: no such
    // throw (or the opponent out of reach); the rest as the okizeme's.
    const OkiStats& Air() const { return air_; }
    // Its risings' (the module rise:1), the probability the next one the attacker is on
    // is guarded through, and its accounts (account 0 its own play, 1 the guard: the
    // risings counted and their swings' sum).
    const RiseStats& Rising() const { return rise_; }
    double RiseChance() const;
    double RiseSeen() const { return riseSeen_; } // the risings it saw; of them, the
    double RiseOn() const { return riseOn_; }     // attacker in a move as it rose
    double RecoilChance() const; // the probability the next recoil guard of its move is answered
    double PressChance() const;  // the probability the next string is held (Rise::press)
    // Its raw specials by their accounts (the module risk:1), tried on `world`'s game for
    // player `side` (nullptr: off: nothing is stopped). RiskStarts: the move (an index
    // into policy()->risk.moves, -1 none) that `action` starts on the game as it is, the
    // game left as it was; `view`: that game's view. RiskChance: the probability that a
    // press starting that move is stopped now.
    void SetRisk(World* world, int side);
    const RiskStats& Risks() const { return risks_; }
    int RiskStarts(const float* view, int action);
    double RiskChance(int move) const;
    // The jump's account (Risk::jump): the probability the next jump at the opponent is
    // stopped, the jumps counted in the match (older ones for less) and their mean swing.
    double JumpChance() const;
    double JumpCount() const { return jumpCount_; }
    double JumpWorth() const;
    bool Mixing() const { return mix_ != nullptr; }
    // Another opponent: what it counted of the last one forgotten.
    void Forget()
    {
        counts_.Clear();
        counted_ = false;
        riseSeen_ = riseOn_ = 0;
        recoilSeen_ = recoilOn_ = 0;
        pressSeen_ = pressOn_ = 0;
        pressHolds_ = pressOpened_ = 0;
        risen_ = false;
        std::fill(riskCount_.begin(), riskCount_.end(), 0.0);
        std::fill(riskTotal_.begin(), riskTotal_.end(), 0.0);
        jumpCount_ = jumpTotal_ = 0;
        risked_ = false;
    }
    const Counts& Seen() const { return counts_; }

private:
    friend class ComboAssist;
    void StopCombo();
    void Observe(const float* view);
    void PushInput(uint8_t controls);
    int Sample(const float* in, bool deterministic);
    void Begin(const float* view, bool deterministic);
    void Result(const float* view);
    void OkiBegin(const float* view, bool deterministic);
    void OkiResult(const float* view);
    void MixResults(const float* view);
    void MixBegins(const float* view, bool deterministic);
    void PressBegin(const float* view, bool deterministic);
    void PressResult(const float* view);
    void ThrowBegin(const float* view, bool deterministic);
    void ThrowResult(const float* view);
    void RiseWatch();
    void PressWatch(const float* v, int a, bool down);
    int RiseAct(int action);
    bool RiseStands();
    bool RiseSteady() const;
    void RiskWatch();
    int RiskAct(const float* view, int action);
    void RiskSettle();

    const Policy* policy_;
    std::mt19937_64 rng_;
    std::vector<float> seen_; // (delay + 1) views, newest first
    bool fresh_ = true;
    std::vector<float> inputs_; // history x 6, newest first
    uint8_t prev_ = 0;
    std::vector<float> inputsBefore_; // (Played) the history and last control byte before
    uint8_t prevBefore_ = 0;          // the last step's input was pushed,
    bool pushed_ = false;             // and whether that step pushed one
    int held_ = 0;
    int last_ = -1;
    uint8_t bytes_ = 0;
    std::vector<float> in_, probs_;

    // The routes (LiveRoutes's state).
    Planner* planner_ = nullptr;
    int side_ = 0;
    double patienceMs_ = 50, againMs_ = 8, waitMs_ = 50;
    bool settle_ = true;
    std::deque<int> queue_; // its inputs chosen at the hit, for the frames until it sees it
    std::deque<bool> queueOwn_; // ... each its own play's (drawn from the network), or a plan's
    // The inputs chosen ahead, queued: `planned` of them (the first) a plan's, the rest
    // its own play's.
    void Queue(const std::vector<int>& actions, size_t planned, size_t own);
    bool pending_ = false;  // a plan asked for
    bool pendingFirst_ = false; // (a combo's first)
    int pendingMove_ = 0, pendingOffset_ = 0;
    std::vector<int> route_; // the route being played (actions), from routeAt_
    size_t routeAt_ = 0;
    bool routeOn_ = false;
    std::vector<int> kept_; // continuation after the queued inputs, if the plan is late
    bool planned_ = false;  // a plan made on a hit of this combo, of move plannedMove_
    int plannedMove_ = 0;
    int hitMove_ = 0, hitAge_ = 0; // its last hit's move, the frames since
    int prevHits_ = 0;
    std::vector<float> values_;
    RouteStats stats_;

    // The planned okizeme.
    MixPlanner* mix_ = nullptr;
    Counts counts_;
    bool counted_ = false;   // a view counted since the last match's end
    bool wasDown_ = false;   // the opponent was down on the frame before (as the game is)
    bool okiWanted_ = false; // a knockdown not planned for yet
    bool okiPending_ = false; // a plan asked for
    std::vector<int> okiRoute_; // what it planned and is playing (an okizeme, or a
    size_t okiAt_ = 0;          // guarded move's follow-up), from okiAt_
    bool okiOn_ = false;
    OkiStats oki_;
    bool pressPending_ = false;  // a pressure plan asked for
    std::vector<int> pressRest_; // what was left of the planned move it was playing then
    int nowAct_ = -1, nowFrame_ = 0; // the opponent's action and its frame, as the game was
    OkiStats press_;
    bool throwWanted_ = false;  // the opponent recovering in the air, not planned from yet
    bool throwPending_ = false; // a catch asked for
    OkiStats air_;

    // Its own rising (rise.py's Rise, the guard by sight), from what it sees.
    double riseSeen_ = 0, riseOn_ = 0; // the risings it saw; the attacker in a move at them
    bool risen_ = false;      // a view seen since the last match's end
    bool riseDown_ = false;   // it saw itself down on the step before
    bool riseMet_ = false;    // this rising: the attacker seen on it
    bool riseDrawn_ = false;  // ... and its guard drawn for
    bool riseVeto_ = false;   // ... guarded through
    int riseHolding_ = 0;     // steps its guard may go on for, now that it is up (Rise::hold)
    int riseQuiet_ = 0;       // ... and the steps the attacker has not gone on
    float riseOldVy_ = 0;     // the attacker's fall in the view one older than the oldest kept
    bool riseRg_ = false;     // the opponent in a recoil guard in the view before
    int riseAnswer_ = 0;      // steps left of its answer to a recoil guard
    int riseFirst_ = 0;       // ... whose first steps (nothing held) are to come
    int riseClear_ = -1;      // ... the press on the second of them (-1: none)
    double recoilSeen_ = 0, recoilOn_ = 0; // the recoil guards of its moves it saw; a counter soon after
    int recoilWatch_ = 0;     // steps left of looking for one
    bool riseMine_ = false;   // itself in a recoil guard in the view before
    bool punishOn_ = false;   // its own recoil guard's follow-up is on
    int punishWait_ = 0;      // ... the steps of guard before its inputs
    size_t punishStep_ = 0;   // ... and the next of them
    int riseLet_ = 0;         // ... and the steps the opponent has been free on the ground
    int pressLeft_ = 0;       // steps left of a held string's guard (Rise::press)
    int pressFar_ = 0;        // ... and the steps the opponent has been out of reach
    bool pressHeld_ = false;  // this string is held
    int pressSince_ = 10000;  // steps since it saw itself in a guard on the ground
    bool pressExit_ = false;  // this string's exit was counted
    double pressSeen_ = 0, pressOn_ = 0; // the exits it saw; of them, the ones caught less the ones that won
    int pressWatch_ = 0;      // steps left of looking for what came of one
    double pressHolds_ = 0, pressOpened_ = 0; // its held strings; of them, the ones it was hit or thrown in
    bool pressCounted_ = false; // this held string was counted opened
    RiseStats rise_;

    // Its raw specials (risk.py's Risk).
    World* riskWorld_ = nullptr;
    int riskSide_ = 0;
    Snapshot riskSnap_;
    std::vector<double> riskCount_, riskTotal_; // the accounts, a move each
    bool risked_ = false;      // a view seen since the last match's end
    int riskT_ = 0;            // steps
    int riskDrawn_ = -1, riskDrawnAt_ = 0; // the press being tried: its move, the step,
    bool riskStop_ = false;                // and whether it is stopped
    int riskOpen_ = -1;        // the use being followed: its move (-1 none), its age,
    int riskAge_ = 0;          // both HP at the press, whether the move was seen
    float riskHp_ = 0, riskOppHp_ = 0;
    bool riskCame_ = false;
    double jumpCount_ = 0, jumpTotal_ = 0; // the jump's account
    int jumpDrawnAt_ = -1000;  // the jump being tried: the step, and whether it is stopped
    int jumpStoppedAt_ = -1000; // the step of the last draw that stopped one (Risk::jumpHold)
    bool jumpStop_ = false;
    bool jumpOpen_ = false;    // the jump being followed: its age, both HP at the press,
    int jumpAge_ = 0;          // whether it saw itself in the air
    float jumpHp_ = 0, jumpOppHp_ = 0;
    bool jumpCame_ = false;
    void JumpSettle();
    int JumpAct(const float* view, int action);
    RiskStats risks_;

    // Its reactions (React).
    void ReactWatch();
    void ReactRound();
    void ReactLast();
    int ReactAct(int action, bool own);
    // The press `bits` played `wait` frames from now on the game as it is, the direction
    // `hold` until then: 1 it touches the opponent, 0 it does not, -1 the agent is hit
    // first or the press starts no move.
    bool HighSeen(const float* v) const;
    bool fallOn_ = false;     // it sees itself in an air hit reaction: drawn for,
    bool fallStop_ = false;   // stopped,
    bool fallNear_ = false;   // the opponent near,
    bool fallFollowed_ = false; // stopped, and followed from where it could have recovered
    bool recSeen_ = false;    // it sees itself in an air recovery
    bool recOpen_ = false;    // a fall being followed: the way out of it (0 a recovery,
    int recArm_ = 0;          // 1 stopped), its age, both HP at its start, hit first in it
    int recAge_ = 0, recSteps_ = 0;
    float recHp_ = 0, recOppHp_ = 0;
    bool recCaught_ = false;
    double recLost_ = 0;      // its own HP lost in it so far
    double recCount_[2] = {0, 0}, recTotal_[2] = {0, 0}; // the account, by the way out
    bool reacted_ = false;    // a view seen since the last match's end
    int grabLevel_ = -1;      // the state of hers that reads a press it sees itself in (0 the
                              // hold, 1-3 the follow-ups): the button it presses, the step
    bool grabPressB_ = false;
    int grabStep_ = 0;
    int grabGuess_[4] = {-1, -1, -1, -1}; // this grab's guesses by state (1 B, 0 C, -1 none)
    int grabLast_ = -1;       // the opponent's action it saw last
    double grabA_[4] = {0, 0, 0, 0}, grabB_[4] = {0, 0, 0, 0}; // what she did after each, seen
    int recQuiet_ = 0;        // steps after a round's end in which no fall is followed
    ReactStats reacts_;

    // Its way in (Approach).
    int ApproachAct(const float* view, int action, bool own);
    float ShotNear(const float* view) const;
    bool wayOn_ = false; // a walk is on: its step, the step of its press (0: not yet)
    int wayAt_ = 0, wayPress_ = 0, wayRest_ = 0;
    ApproachStats ways_;

public:
    const ReactStats& Reacts() const { return reacts_; }
    const ApproachStats& Ways() const { return ways_; }
    // The probability the next fall near the opponent is not recovered from, and the
    // account's mean of a way out (0 a recovery, 1 a fall stopped), in HP.
    double RecoverStop() const;
    double RecoverWorth(int arm) const;
};

// For a local human. Step plans before the fight advances, then Input
// arbitrates against the actual pad on the very frame the game reads it.
class ComboAssist {
public:
    uint8_t Step(Player& player, const float* view, bool hitReaction);
    uint8_t Input(Player& player, uint8_t manual, uint8_t combo);
    bool Active() const { return active_; }
    int starts = 0, interrupts = 0;

private:
    uint8_t previous_ = 0;
    bool active_ = false, cancelled_ = false;
};

} // namespace agent
} // namespace efz

#endif
