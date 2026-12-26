// A trained agent's network and an agent playing one side (policy.h).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <random>

#include "platform.h"
#include "agent/observe.h"
#include "agent/policy.h"
#include "agent/routes.h"

namespace efz {
namespace agent {

namespace {

const char kMagic[8] = {'E', 'F', 'Z', 'A', 'G', 'E', 'N', 'T'};
const uint32_t kFormat = 2;   // the newest format read (1 is read too)
const int kInputFeatures = 6; // per step of history: forward-back, up-down, A B C D pressed
const int kComboHits = 30;    // the view's self_combo_hits (/ 30)
const int kSelfAction = 18;   // self_action: the move that hit
const int kOppCharacter = 66; // opp_character

// The modules this game plays, each up to its version.
const struct {
    const char* name;
    int version;
} kModules[] = {{"policy", 2}, {"routes", 2}, {"chooser", 1}, {"okiplan", 4},
               {"pressplan", 2}, {"airthrow", 1}, {"rise", 1}, {"risk", 1}, {"react", 1},
               {"approach", 1}};

int Hits(const float* view)
{
    return (int)nearbyintf(view[kComboHits] * 30);
}

const int kOppAction = 50;    // opp_action
const int kOppFrame = 51;     // opp_action_frame
const int kSelfHitstun = 20;  // self_hitstun

// A guard (src/efz.h: the guards, the air guard, the recoil guards).
bool IsGuard(int a)
{
    return (a >= 0x96 && a <= 0x9c) || (a >= 0xa8 && a <= 0xaa);
}

// The opponent is knocked down (src/efz.h: rising, the knockdowns, lying).
bool IsDown(const float* view)
{
    int a = (int)nearbyintf(view[kOppAction]);
    return a >= 0x60 && a <= 0x63;
}

struct Tensor {
    int type = 0; // 0 float32, 1 int32, 2 uint8
    std::vector<uint32_t> dims;
    std::vector<float> f;
    std::vector<int32_t> i;
    std::vector<uint8_t> u;
    size_t Count() const
    {
        size_t n = 1;
        for (uint32_t d : dims)
            n *= d;
        return n;
    }
};

typedef std::map<std::string, std::string> Keys;
typedef std::map<std::string, Tensor> Tensors;

class Reader {
public:
    Reader(const unsigned char* p, size_t n) : p_(p), end_(p + n) {}
    bool Bytes(void* out, size_t n)
    {
        if ((size_t)(end_ - p_) < n)
            return false;
        memcpy(out, p_, n);
        p_ += n;
        return true;
    }
    template <class T> bool Get(T* v) { return Bytes(v, sizeof(T)); }

private:
    const unsigned char* p_;
    const unsigned char* end_;
};

int ToInt(const Keys& keys, const std::string& key, int fallback)
{
    auto it = keys.find(key);
    return it == keys.end() || it->second.empty() ? fallback : atoi(it->second.c_str());
}

float ToFloat(const Keys& keys, const std::string& key, float fallback)
{
    auto it = keys.find(key);
    return it == keys.end() || it->second.empty() ? fallback : (float)strtod(it->second.c_str(), nullptr);
}

// The text's "key=value" lines.
Keys ReadKeys(const std::string& text)
{
    Keys keys;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        size_t eq = line.find('=');
        if (eq != std::string::npos)
            keys[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return keys;
}

std::string Playable()
{
    std::string s;
    for (const auto& m : kModules)
        s += (s.empty() ? "" : ", ") + std::string(m.name) + ":" + std::to_string(m.version);
    return s;
}

// A module list ("policy:1,routes:1"): its supported versions, and the first module this game doesn't
// play, or not in that version ("" if it plays them all).
std::string Unplayable(const std::string& list, std::map<std::string, int>* versions)
{
    for (size_t at = 0; at < list.size();) {
        size_t end = list.find(',', at);
        if (end == std::string::npos)
            end = list.size();
        std::string item = list.substr(at, end - at);
        at = end + 1;
        if (item.empty())
            continue;
        size_t colon = item.find(':');
        std::string name = item.substr(0, colon);
        int version = colon == std::string::npos ? 1 : atoi(item.c_str() + colon + 1);
        (*versions)[name] = version;
        bool known = false;
        for (const auto& m : kModules)
            known = known || (name == m.name && version >= 1 && version <= m.version);
        if (!known)
            return item;
    }
    return "";
}

// A network of the file (policy.h's Net): its features (keys prefix + "features",
// tensors under tprefix + "features."), activation, hidden layers (keys prefix +
// "layers", tensors layer + ".K"), its output layer `outName`; it takes `width` numbers.
bool ReadNet(Net* net, const Keys& keys, Tensors& tensors, const std::string& prefix,
             const std::string& tprefix, const std::string& layer, const std::string& outName,
             int width, int view, const std::string& whose, std::string* error)
{
    auto key = [&](const std::string& k) {
        auto it = keys.find(prefix + k);
        return it == keys.end() ? std::string() : it->second;
    };
    net->width = width;
    net->view = view;
    std::string features = key("features"), activation = key("activation");
    net->efzFeatures = features == "efz";
    if (!net->efzFeatures && features != "flat") {
        *error = whose + " features are '" + features + "': this game knows efz and flat";
        return false;
    }
    net->tanh = activation == "tanh";
    if (!net->tanh && activation != "relu") {
        *error = whose + " activation is '" + activation + "': this game knows relu and tanh";
        return false;
    }
    auto take = [&](const std::string& tname, int type, size_t dims, Tensor* out) {
        auto it = tensors.find(tname);
        if (it == tensors.end() || it->second.type != type || it->second.dims.size() != dims) {
            *error = "the agent file has no " + tname + " of the right shape";
            return false;
        }
        *out = std::move(it->second);
        tensors.erase(it);
        return true;
    };
    int in = width;
    if (net->efzFeatures) {
        net->selfAction = ToInt(keys, "self_action", 18);
        net->oppAction = ToInt(keys, "opp_action", 50);
        net->selfChar = ToInt(keys, "self_char", 34);
        net->oppChar = ToInt(keys, "opp_char", 66);
        net->actionVocab = ToInt(keys, "action_vocab", 1024);
        net->characters = ToInt(keys, "characters", 25);
        const std::string f = tprefix + "features.";
        Tensor cont, mean, scale, action, own, chr;
        if (!take(f + "cont", 1, 1, &cont) || !take(f + "mean", 0, 1, &mean) ||
            !take(f + "scale", 0, 1, &scale) || !take(f + "action", 0, 2, &action) ||
            !take(f + "own_action", 0, 2, &own) || !take(f + "char", 0, 2, &chr))
            return false;
        size_t n = cont.i.size();
        if (mean.f.size() != n || scale.f.size() != n ||
            action.dims[0] != (uint32_t)net->actionVocab ||
            own.dims[0] != (uint32_t)(net->actionVocab * net->characters) ||
            own.dims[1] != action.dims[1] || chr.dims[0] != (uint32_t)net->characters) {
            *error = whose + " features don't fit together";
            return false;
        }
        for (int32_t c : cont.i) {
            if (c < 0 || c >= width) {
                *error = whose + " features read past its view";
                return false;
            }
        }
        for (int c : {net->selfAction, net->oppAction, net->selfChar, net->oppChar}) {
            if (c < 0 || c >= width) {
                *error = whose + " features read past its view";
                return false;
            }
        }
        // (a file of the view before the gauges: its input history is where the game
        // keeps it, after the whole view)
        for (int32_t& c : cont.i) {
            if (c >= view)
                c += kObsDim - view;
        }
        net->cont = std::move(cont.i);
        net->mean = std::move(mean.f);
        net->scale = std::move(scale.f);
        net->actionDim = (int)action.dims[1];
        net->charDim = (int)chr.dims[1];
        net->action = std::move(action.f);
        net->ownAction = std::move(own.f);
        net->chr = std::move(chr.f);
        in = (int)net->cont.size() + 4 * net->actionDim + 2 * net->charDim;
    }
    int layers = ToInt(keys, prefix + "layers", 0);
    if (layers < 0 || layers > 16) {
        *error = whose + " network has " + std::to_string(layers) + " layers";
        return false;
    }
    net->layers.assign(layers, Net::Dense());
    for (int k = 0; k <= layers; k++) {
        Net::Dense& d = k < layers ? net->layers[k] : net->out;
        std::string base = k < layers ? layer + "." + std::to_string(k) : outName;
        Tensor w, b;
        if (!take(base + ".weight", 0, 2, &w) || !take(base + ".bias", 0, 1, &b))
            return false;
        if (w.dims[1] != (uint32_t)in || b.dims[0] != w.dims[0]) {
            *error = whose + " layer " + base + " doesn't fit the one before";
            return false;
        }
        d.in = in;
        d.out = (int)w.dims[0];
        d.weight = std::move(w.f);
        d.bias = std::move(b.f);
        in = d.out;
    }
    return true;
}

// efz_env.history.InputHistory.push: the newest step first.
void Push(std::vector<float>& h, uint8_t& prev, uint8_t c)
{
    if (h.empty())
        return;
    std::copy_backward(h.begin(), h.end() - kInputFeatures, h.end());
    float* f = h.data();
    f[0] = (float)((c & 0x01) != 0) - (float)((c & 0x02) != 0); // forward, back
    f[1] = (float)((c & 0x08) != 0) - (float)((c & 0x04) != 0); // up, down
    unsigned pressed = (unsigned)(c & ~prev) >> 4;
    for (int b = 0; b < 4; b++)
        f[2 + b] = (float)((pressed >> b) & 1);
    prev = c;
}

} // namespace

bool Policy::Load(const char* path, std::string* error)
{
    FILE* f = OpenPath(path, "rb");
    if (!f) {
        *error = std::string("can't open ") + path;
        return false;
    }
    std::vector<unsigned char> data;
    unsigned char buf[1 << 16];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        data.insert(data.end(), buf, buf + n);
    fclose(f);
    return Parse(data.data(), data.size(), error);
}

bool Policy::Peek(const char* path, std::string* name, int* character, std::string* version,
                  std::string* error)
{
    FILE* f = OpenPath(path, "rb");
    if (!f) {
        *error = std::string("can't open ") + path;
        return false;
    }
    unsigned char head[16];
    bool ok = fread(head, 1, 16, f) == 16 && memcmp(head, kMagic, 8) == 0;
    uint32_t format = 0, size = 0;
    if (ok) {
        memcpy(&format, head + 8, 4);
        memcpy(&size, head + 12, 4);
        ok = format >= 1 && format <= kFormat && size < (1u << 20);
    }
    std::string text(ok ? size : 0, '\0');
    ok = ok && (size == 0 || fread(&text[0], 1, size, f) == size);
    fclose(f);
    if (!ok) {
        *error = format > kFormat ? "an agent file of format " + std::to_string(format) +
                                        ": a newer game plays it"
                                  : std::string("not an agent file");
        return false;
    }
    Keys keys = ReadKeys(text);
    *name = keys.count("name") ? keys["name"] : std::string("agent");
    *character = ToInt(keys, "character", -1);
    if (*character < -1 || *character >= kCharacters)
        *character = -1;
    *version = keys["version"];
    return true;
}

bool Policy::Parse(const unsigned char* data, size_t size, std::string* error)
{
    Reader r(data, size);
    char magic[8];
    uint32_t fileFormat = 0, textSize = 0, count = 0;
    if (!r.Bytes(magic, 8) || memcmp(magic, kMagic, 8) != 0) {
        *error = "not an agent file (export one with python/examples/export_agent.py)";
        return false;
    }
    if (!r.Get(&fileFormat) || fileFormat < 1 || fileFormat > kFormat) {
        *error = "an agent file of format " + std::to_string(fileFormat) + "; this game reads 1 to " +
                 std::to_string(kFormat) + (fileFormat > kFormat ? ": a newer game plays it" : "");
        return false;
    }
    format = (int)fileFormat;
    std::string text;
    if (!r.Get(&textSize) || textSize > size) {
        *error = "the agent file is cut short";
        return false;
    }
    text.resize(textSize);
    if (textSize && !r.Bytes(&text[0], textSize)) {
        *error = "the agent file is cut short";
        return false;
    }
    Keys keys = ReadKeys(text);
    Tensors tensors;
    if (!r.Get(&count)) {
        *error = "the agent file is cut short";
        return false;
    }
    for (uint32_t k = 0; k < count; k++) {
        uint16_t nameSize = 0;
        uint8_t type = 0, ndim = 0;
        std::string tname;
        Tensor t;
        if (!r.Get(&nameSize)) {
            *error = "the agent file is cut short";
            return false;
        }
        tname.resize(nameSize);
        if ((nameSize && !r.Bytes(&tname[0], nameSize)) || !r.Get(&type) || !r.Get(&ndim) ||
            type > 2 || ndim > 4) {
            *error = "the agent file is damaged";
            return false;
        }
        t.type = type;
        t.dims.resize(ndim);
        for (uint8_t d = 0; d < ndim; d++) {
            if (!r.Get(&t.dims[d])) {
                *error = "the agent file is cut short";
                return false;
            }
        }
        size_t n = t.Count();
        if (n > size) {
            *error = "the agent file is damaged";
            return false;
        }
        bool ok;
        if (type == 0) {
            t.f.resize(n);
            ok = r.Bytes(t.f.data(), n * 4);
        } else if (type == 1) {
            t.i.resize(n);
            ok = r.Bytes(t.i.data(), n * 4);
        } else {
            t.u.resize(n);
            ok = r.Bytes(t.u.data(), n);
        }
        if (!ok) {
            *error = "the agent file is cut short";
            return false;
        }
        tensors[tname] = std::move(t);
    }

    // What it is made of: format 2 says; format 1 was the policy and perhaps its routes.
    int routeCount = ToInt(keys, "routes", 0);
    if (format >= 2) {
        modules = keys["modules"];
        if (modules.empty()) {
            *error = "the agent file doesn't say what it is made of (its modules)";
            return false;
        }
    } else {
        modules = routeCount > 0 ? "policy:1,routes:1" : "policy:1";
    }
    std::map<std::string, int> versions;
    std::string unplayable = Unplayable(modules, &versions);
    if (!unplayable.empty()) {
        *error = "the agent has the module " + unplayable + ", which this game doesn't play (it "
                 "plays " + Playable() + "): a newer game does";
        return false;
    }
    bool hasRoutes = versions.count("routes"), hasChooser = versions.count("chooser");
    if (!versions.count("policy") || hasRoutes != (routeCount > 0) || (hasChooser && !hasRoutes)) {
        *error = "the agent file's parts don't fit its modules (" + modules + ")";
        return false;
    }

    name = keys.count("name") ? keys["name"] : std::string("agent");
    version = keys["version"];
    about.clear();
    for (const auto& kv : keys) {
        if (kv.first.compare(0, 7, "source.") == 0 || kv.first == "exporter" ||
            kv.first == "exported" || kv.first == "dropped")
            about[kv.first] = kv.second;
    }
    character = ToInt(keys, "character", -1);
    if (character < -1 || character >= kCharacters)
        character = -1;
    frameSkip = std::max(1, ToInt(keys, "frame_skip", 1));
    history = std::max(0, ToInt(keys, "history", 0));
    delay = std::max(0, ToInt(keys, "delay", 0));
    width_ = ToInt(keys, "width", 0);
    table.clear();
    const std::string& hex = keys["table"];
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        table.push_back((uint8_t)strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
    // The view it was trained on (policy:2's key `view`): this game's, or with no key
    // the one before the characters' gauges. (Not read off the width: a network may take
    // fewer of its input history's numbers than it keeps.)
    view_ = ToInt(keys, "view", kObsDimBefore);
    if (view_ != kObsDim && view_ != kObsDimBefore) {
        *error = "the agent's view has " + std::to_string(view_) + " numbers: this game's has " +
                 std::to_string(kObsDim) + " (or " + std::to_string(kObsDimBefore) +
                 ", a file made before the characters' gauges)";
        return false;
    }
    if (keys.count("view") && versions["policy"] < 2) {
        *error = "the agent file names its view and is not policy:2";
        return false;
    }
    if (width_ <= 0 || (long long)width_ > (long long)view_ + (long long)history * kInputFeatures) {
        *error = "the agent's network takes " + std::to_string(width_) +
                 " numbers: more than its view and its history";
        return false;
    }
    view_ = std::min(view_, width_);

    // policy:1
    if (!ReadNet(&net_, keys, tensors, "", "", "pi", "action", width_, view_, "the agent's", error))
        return false;
    if (net_.Outputs() != (int)table.size() || table.empty()) {
        *error = "the agent has " + std::to_string(net_.Outputs()) + " actions and " +
                 std::to_string(table.size()) + " control bytes for them";
        return false;
    }

    auto take = [&](const std::string& tname, int type, size_t dims, Tensor* out) {
        auto it = tensors.find(tname);
        if (it == tensors.end() || it->second.type != type || it->second.dims.size() != dims) {
            *error = "the agent file has no " + tname + " of the right shape";
            return false;
        }
        *out = std::move(it->second);
        return true;
    };

    // routes:1 (routes.h)
    routes = Routes();
    if (hasRoutes) {
        if (frameSkip != 1 || delay <= 0 || history <= 0) {
            *error = "the agent's routes need it to decide every frame, with a delay and its "
                     "input history";
            return false;
        }
        Tensor starter, opponent, offset, actions;
        if (!take("routes.starter", 1, 1, &starter) || !take("routes.opponent", 1, 1, &opponent) ||
            !take("routes.offset", 1, 1, &offset) || !take("routes.actions", 2, 1, &actions))
            return false;
        if (starter.i.size() != (size_t)routeCount || opponent.i.size() != (size_t)routeCount ||
            offset.i.size() != (size_t)routeCount + 1 || offset.i[0] != 0 ||
            (size_t)offset.i[routeCount] != actions.u.size()) {
            *error = "the agent's routes don't fit together";
            return false;
        }
        for (int k = 0; k < routeCount; k++) {
            if (offset.i[k + 1] < offset.i[k]) {
                *error = "the agent's routes don't fit together";
                return false;
            }
            Routes::Route rt;
            rt.starter = starter.i[k];
            rt.opponent = opponent.i[k];
            rt.begin = (uint32_t)offset.i[k];
            rt.size = (uint32_t)(offset.i[k + 1] - offset.i[k]);
            routes.list.push_back(rt);
            routes.byStarter[rt.starter].push_back(k);
        }
        for (uint8_t a : actions.u) {
            if (a >= table.size()) {
                *error = "the agent's routes play actions it hasn't got";
                return false;
            }
        }
        routes.actions = std::move(actions.u);
        // The planner's pool: the file's (routes joined at their moves' hits, in the order
        // the planner takes them), else the routes themselves.
        int poolCount = ToInt(keys, "route_pool", 0);
        if (poolCount > 0) {
            Tensor route, at, by;
            if (!take("routes.pool.route", 1, 1, &route) || !take("routes.pool.at", 1, 1, &at) ||
                !take("routes.pool.starter", 1, 1, &by))
                return false;
            if (route.i.size() != (size_t)poolCount || at.i.size() != (size_t)poolCount ||
                by.i.size() != (size_t)poolCount) {
                *error = "the agent's routes don't fit together";
                return false;
            }
            for (int k = 0; k < poolCount; k++) {
                int rk = route.i[k];
                if (rk < 0 || rk >= routeCount || at.i[k] < 0 ||
                    (uint32_t)at.i[k] >= routes.list[rk].size) {
                    *error = "the agent's routes don't fit together";
                    return false;
                }
                routes.pool.push_back(Routes::Entry{rk, at.i[k]});
                routes.poolByStarter[by.i[k]].push_back(k);
            }
        } else {
            for (int k = 0; k < routeCount; k++) {
                routes.pool.push_back(Routes::Entry{k, 0});
                routes.poolByStarter[routes.list[k].starter].push_back(k);
            }
        }
        routes.perStart = std::max(1, ToInt(keys, "route_per_start", 12));
        if ((versions.at("routes") == 2) != (keys.count("route_context_keep") > 0) ||
            (versions.at("routes") == 2) != (tensors.count("routes.pool.context") > 0)) {
            *error = "route contexts differ from the declared routes module";
            return false;
        }
        if (versions.at("routes") == 2) {
            Tensor context;
            routes.contextKeep = ToInt(keys, "route_context_keep", -1);
            if (poolCount <= 0 || !take("routes.pool.context", 0, 2, &context) ||
                context.dims[0] != routes.pool.size() || context.dims[1] != Routes::kContextWidth ||
                routes.contextKeep < 0 || routes.contextKeep >= routes.perStart ||
                !std::all_of(context.f.begin(), context.f.end(), [](float x) { return std::isfinite(x); })) {
                *error = "invalid recorded route contexts";
                return false;
            }
            routes.context = std::move(context.f);
        }
        routes.limit = std::max(1, ToInt(keys, "route_limit", 900));
        routes.byVictim = ToInt(keys, "route_by_victim", 0) != 0;
        routes.replan = ToInt(keys, "route_replan", 0) != 0;
        routes.ending = std::max(0, ToInt(keys, "route_ending", 0));
        routes.confirm = std::max(0, ToInt(keys, "route_confirm", 0));
        const std::string& victims = keys["route_victims"];
        for (size_t at = 0; at < victims.size();) {
            size_t end = victims.find(',', at);
            if (end == std::string::npos)
                end = victims.size();
            int c = atoi(victims.substr(at, end - at).c_str());
            if (c >= 0 && c < kCharacters)
                routes.victims.push_back(c);
            at = end + 1;
        }
        routes.source = keys["route_source"];
    }

    // chooser:1
    chooser = Chooser();
    if (hasChooser) {
        if (!ReadNet(&chooser.net, keys, tensors, "chooser_", "chooser.", "chooser.layer",
                     "chooser.out", width_, view_, "the chooser's", error))
            return false;
        if (chooser.net.Outputs() != routeCount + 1) {
            *error = "the agent's chooser is of " + std::to_string(chooser.net.Outputs() - 1) +
                     " routes, its library of " + std::to_string(routeCount);
            return false;
        }
        chooser.perStart = std::max(1, ToInt(keys, "chooser_per_start", 12));
        chooser.margin = ToFloat(keys, "chooser_margin", 200);
    }

    // okiplan:1 (mix.h)
    mix = Mix();
    if (versions.count("okiplan")) {
        if (frameSkip != 1 || delay <= 0 || history <= 0) {
            *error = "the agent's planned okizeme needs it to decide every frame, with a delay "
                     "and its input history";
            return false;
        }
        int count = ToInt(keys, "oki_entries", 0);
        Tensor offset, actions, dist, air, rise, moveAt, kind, victim, corner;
        Tensor wchar, wneeds, wpress, woffset, wbytes, ichar, iaction;
        if (!take("oki.offset", 1, 1, &offset) || !take("oki.actions", 2, 1, &actions) ||
            !take("oki.dist", 1, 1, &dist) || !take("oki.air", 2, 1, &air) ||
            !take("oki.rise", 1, 1, &rise) || !take("oki.move_at", 1, 1, &moveAt) ||
            !take("oki.kind", 1, 1, &kind) || !take("oki.victim", 1, 1, &victim) ||
            !take("oki.corner", 1, 1, &corner) || !take("oki.wake.character", 1, 1, &wchar) ||
            !take("oki.wake.needs", 1, 1, &wneeds) || !take("oki.wake.press", 1, 1, &wpress) ||
            !take("oki.wake.offset", 1, 1, &woffset) || !take("oki.wake.bytes", 2, 1, &wbytes) ||
            !take("oki.invincible.character", 1, 1, &ichar) ||
            !take("oki.invincible.action", 1, 1, &iaction))
            return false;
        size_t n = (size_t)std::max(0, count), steps = actions.u.size(), moves = wchar.i.size();
        bool fits = n > 0 && offset.i.size() == n + 1 && offset.i[0] == 0 &&
                    (size_t)offset.i[n] == steps && dist.i.size() == steps && air.u.size() == steps &&
                    rise.i.size() == n && moveAt.i.size() == n && kind.i.size() == n &&
                    victim.i.size() == n && corner.i.size() == n && wneeds.i.size() == moves &&
                    wpress.i.size() == moves && woffset.i.size() == moves + 1 &&
                    woffset.i[0] == 0 && (size_t)woffset.i[moves] == wbytes.u.size() &&
                    ichar.i.size() == iaction.i.size();
        for (size_t k = 0; fits && k < n; k++)
            fits = offset.i[k] <= offset.i[k + 1];
        for (size_t k = 0; fits && k < moves; k++)
            fits = woffset.i[k] <= woffset.i[k + 1] && wpress.i[k] >= 0;
        for (size_t k = 0; fits && k < steps; k++)
            fits = actions.u[k] < table.size();
        if (!fits) {
            *error = "the agent's okizeme library doesn't fit together";
            return false;
        }
        mix.entries.resize(n);
        for (size_t k = 0; k < n; k++) {
            Mix::Entry& e = mix.entries[k];
            e.begin = (uint32_t)offset.i[k];
            e.size = (uint32_t)(offset.i[k + 1] - offset.i[k]);
            e.rise = rise.i[k];
            e.moveAt = moveAt.i[k];
            e.kind = kind.i[k];
            e.victim = victim.i[k];
            e.corner = corner.i[k] != 0;
        }
        mix.actions = std::move(actions.u);
        mix.dist = std::move(dist.i);
        mix.air = std::move(air.u);
        mix.wake.resize(moves);
        for (size_t k = 0; k < moves; k++) {
            Mix::Reversal& m = mix.wake[k];
            m.character = wchar.i[k];
            m.needs = wneeds.i[k];
            m.press = wpress.i[k];
            m.bytes.assign(wbytes.u.begin() + woffset.i[k], wbytes.u.begin() + woffset.i[k + 1]);
        }
        mix.invincible.assign((size_t)Mix::kCharacters * Mix::kActs, 0);
        for (size_t k = 0; k < ichar.i.size(); k++) {
            int c = ichar.i[k], a = iaction.i[k];
            if (c >= 0 && c < Mix::kCharacters && a >= 0 && a < Mix::kActs)
                mix.invincible[(size_t)c * Mix::kActs + a] = 1;
        }
        const std::string& kindNames = keys["oki_kinds"];
        for (size_t at = 0; at <= kindNames.size();) {
            size_t end = kindNames.find('|', at);
            if (end == std::string::npos)
                end = kindNames.size();
            mix.kinds.push_back(kindNames.substr(at, end - at));
            at = end + 1;
        }
        mix.perPlan = std::max(1, ToInt(keys, "oki_per_plan", 6));
        mix.perClass = std::max(1, ToInt(keys, "oki_per_class", 2));
        mix.window = std::max(1, ToInt(keys, "oki_window", 45));
        mix.wait = std::max(0, ToInt(keys, "oki_wait", 40));
        mix.tolerance = std::max(0, ToInt(keys, "oki_tolerance", 24));
        mix.temperature = std::max(1e-6f, ToFloat(keys, "oki_temperature", 200));
        mix.doubt = std::min(1.0f, std::max(0.0f, ToFloat(keys, "oki_doubt", 0)));
        mix.hitWorth = ToFloat(keys, "oki_hit_worth", 1300);
        mix.hurtWorth = ToFloat(keys, "oki_hurt_worth", 1200);
        mix.prior = std::max(0.0f, ToFloat(keys, "oki_prior", 6));
        mix.decay = std::min(1.0f, std::max(0.0f, ToFloat(keys, "oki_decay", 0.7f)));
        mix.skip = std::min(1.0f, std::max(0.0f, ToFloat(keys, "oki_skip", 0)));
        mix.think = std::min(60, std::max(0, ToInt(keys, "oki_think", 0)));
        mix.sight = std::min(60, std::max(0, ToInt(keys, "oki_sight", 0)));
        mix.bait = std::max(0.0f, ToFloat(keys, "oki_bait", 0));
        mix.out = ToInt(keys, "oki_out", 0) != 0;
        mix.meaty = std::min(60, std::max(0, ToInt(keys, "oki_meaty", 0)));
        mix.touch = std::max(0.0f, ToFloat(keys, "oki_touch", 0));
        mix.walk = std::max(0, ToInt(keys, "oki_walk", 0));
        mix.lead = ToInt(keys, "oki_lead", 0) != 0;
        mix.ready = ToInt(keys, "oki_ready", 0) != 0;
        mix.source = keys["oki_source"];
    }

    // pressplan:1 (mix.h's Press)
    press = Press();
    if (versions.count("pressplan")) {
        if (frameSkip != 1 || delay <= 0 || history <= 0) {
            *error = "the agent's planned pressure needs it to decide every frame, with a delay "
                     "and its input history";
            return false;
        }
        int count = ToInt(keys, "press_entries", 0);
        Tensor offset, actions, adv, distance, kind, victim, corner;
        Tensor rchar, rneeds, rpress, roffset, rbytes, ichar, iaction;
        if (!take("press.offset", 1, 1, &offset) || !take("press.actions", 2, 1, &actions) ||
            !take("press.adv", 1, 1, &adv) || !take("press.distance", 1, 1, &distance) ||
            !take("press.kind", 1, 1, &kind) || !take("press.victim", 1, 1, &victim) ||
            !take("press.corner", 1, 1, &corner) || !take("press.rev.character", 1, 1, &rchar) ||
            !take("press.rev.needs", 1, 1, &rneeds) || !take("press.rev.press", 1, 1, &rpress) ||
            !take("press.rev.offset", 1, 1, &roffset) || !take("press.rev.bytes", 2, 1, &rbytes) ||
            !take("press.invincible.character", 1, 1, &ichar) ||
            !take("press.invincible.action", 1, 1, &iaction))
            return false;
        size_t n = (size_t)std::max(0, count), steps = actions.u.size(), moves = rchar.i.size();
        bool fits = n > 0 && offset.i.size() == n + 1 && offset.i[0] == 0 &&
                    (size_t)offset.i[n] == steps && adv.i.size() == n && distance.i.size() == n &&
                    kind.i.size() == n && victim.i.size() == n && corner.i.size() == n &&
                    rneeds.i.size() == moves && rpress.i.size() == moves &&
                    roffset.i.size() == moves + 1 && roffset.i[0] == 0 &&
                    (size_t)roffset.i[moves] == rbytes.u.size() &&
                    ichar.i.size() == iaction.i.size();
        for (size_t k = 0; fits && k < n; k++)
            fits = offset.i[k] <= offset.i[k + 1];
        for (size_t k = 0; fits && k < moves; k++)
            fits = roffset.i[k] <= roffset.i[k + 1] && rpress.i[k] >= 0;
        for (size_t k = 0; fits && k < steps; k++)
            fits = actions.u[k] < table.size();
        if (!fits) {
            *error = "the agent's pressure library doesn't fit together";
            return false;
        }
        press.entries.resize(n);
        for (size_t k = 0; k < n; k++) {
            Press::Entry& e = press.entries[k];
            e.begin = (uint32_t)offset.i[k];
            e.size = (uint32_t)(offset.i[k + 1] - offset.i[k]);
            e.adv = adv.i[k];
            e.distance = distance.i[k];
            e.kind = kind.i[k];
            e.victim = victim.i[k];
            e.corner = corner.i[k] != 0;
        }
        press.actions = std::move(actions.u);
        press.reversals.resize(moves);
        for (size_t k = 0; k < moves; k++) {
            Mix::Reversal& m = press.reversals[k];
            m.character = rchar.i[k];
            m.needs = rneeds.i[k];
            m.press = rpress.i[k];
            m.bytes.assign(rbytes.u.begin() + roffset.i[k], rbytes.u.begin() + roffset.i[k + 1]);
        }
        press.invincible.assign((size_t)Mix::kCharacters * Mix::kActs, 0);
        for (size_t k = 0; k < ichar.i.size(); k++) {
            int c = ichar.i[k], a = iaction.i[k];
            if (c >= 0 && c < Mix::kCharacters && a >= 0 && a < Mix::kActs)
                press.invincible[(size_t)c * Mix::kActs + a] = 1;
        }
        const std::string& kindNames = keys["press_kinds"];
        for (size_t at = 0; at <= kindNames.size();) {
            size_t end = kindNames.find('|', at);
            if (end == std::string::npos)
                end = kindNames.size();
            press.kinds.push_back(kindNames.substr(at, end - at));
            at = end + 1;
        }
        press.perPlan = std::max(1, ToInt(keys, "press_per_plan", 4));
        press.perClass = std::max(1, ToInt(keys, "press_per_class", 2));
        press.window = std::max(1, ToInt(keys, "press_window", 40));
        press.wait = std::max(0, ToInt(keys, "press_wait", 24));
        press.tolerance = std::max(0, ToInt(keys, "press_tolerance", 16));
        press.slack = std::max(0, ToInt(keys, "press_slack", 2));
        press.near = std::max(1, ToInt(keys, "press_near", 160));
        press.maxWait = std::max(0, ToInt(keys, "press_max_wait", 20));
        press.temperature = std::max(1e-6f, ToFloat(keys, "press_temperature", 200));
        press.doubt = std::min(1.0f, std::max(0.0f, ToFloat(keys, "press_doubt", 0.3f)));
        press.hitWorth = ToFloat(keys, "press_hit_worth", 1300);
        press.hurtWorth = ToFloat(keys, "press_hurt_worth", 1200);
        press.prior = std::max(0.0f, ToFloat(keys, "press_prior", 8));
        press.skip = std::min(1.0f, std::max(0.0f, ToFloat(keys, "press_skip", 0.05f)));
        press.sight = std::min(60, std::max(0, ToInt(keys, "press_sight", 0)));
        press.source = keys["press_source"];
    }

    // airthrow:1 (mix.h's Catch)
    air = Catch();
    if (versions.count("airthrow")) {
        if (frameSkip != 1 || delay <= 0 || history <= 0) {
            *error = "the agent's air throw of a recovery needs it to decide every frame, with "
                     "a delay and its input history";
            return false;
        }
        air.on = true;
        air.near = std::max(1, ToInt(keys, "air_near", 320));
    }

    // rise:1 (Rise)
    rise = Rise();
    if (versions.count("rise")) {
        if (frameSkip != 1 || delay <= 0) {
            *error = "the agent's guard on rising needs it to decide every frame, with a delay";
            return false;
        }
        // (the control bytes relative: back 0x02, down 0x04)
        for (size_t a = 0; a < table.size(); a++) {
            if (table[a] == 0x02 && rise.stand < 0)
                rise.stand = (int)a;
            if (table[a] == 0x06 && rise.crouch < 0)
                rise.crouch = (int)a;
            if (table[a] == 0x00 && rise.idle < 0)
                rise.idle = (int)a;
            if (table[a] == 0x10 && rise.pressA < 0)
                rise.pressA = (int)a;
            if (table[a] == 0x14 && rise.press2A < 0)
                rise.press2A = (int)a;
        }
        if (rise.stand < 0 || rise.crouch < 0) {
            *error = "the agent's guard on rising needs actions that hold back and down-back";
            return false;
        }
        rise.on = true;
        rise.prior = std::max(0.01f, ToFloat(keys, "rise_prior", 2));
        rise.meaty = ToFloat(keys, "rise_meaty", 0.56f);
        rise.low = ToFloat(keys, "rise_low", 0.3f);
        rise.high = std::max(rise.low + 1e-6f, ToFloat(keys, "rise_high", 0.6f));
        rise.near = std::max(0.0f, ToFloat(keys, "rise_near", 0));
        rise.fly = std::max(0.0f, ToFloat(keys, "rise_fly", 200));
        rise.decay = std::min(1.0f, std::max(0.0f, ToFloat(keys, "rise_decay", 0.7f)));
        rise.land = ToFloat(keys, "rise_land", 0) != 0;
        rise.sight = std::min(delay, std::max(0, ToInt(keys, "rise_sight", 0)));
        rise.hold = std::max(0, ToInt(keys, "rise_hold", 0));
        rise.gap = std::max(1, ToInt(keys, "rise_gap", 8));
        rise.recoil = rise.idle < 0 ? 0 : std::max(0, ToInt(keys, "rise_recoil", 0));
        rise.recoilNear = std::max(0.0f, ToFloat(keys, "rise_recoil_near", 240));
        rise.recoilGap = std::max(1, ToInt(keys, "rise_recoil_gap", 8));
        rise.recoilPress = std::max(0, ToInt(keys, "rise_recoil_press", 22));
        rise.recoilClear = ToFloat(keys, "rise_recoil_clear", 1) != 0 && rise.pressA >= 0 &&
                           rise.press2A >= 0;
        rise.recoilSteady = std::max(0, ToInt(keys, "rise_recoil_steady", 12));
        rise.recoilLet = ToFloat(keys, "rise_recoil_let", 0) != 0;
        rise.recoilPrior = std::max(0.01f, ToFloat(keys, "rise_recoil_prior", 2));
        rise.recoilCounter = ToFloat(keys, "rise_recoil_counter", 0.6f);
        rise.recoilLow = ToFloat(keys, "rise_recoil_low", 0.3f);
        rise.recoilHigh = std::max(rise.recoilLow + 1e-6f, ToFloat(keys, "rise_recoil_high", 0.6f));
        rise.recoilSoon = std::max(0, ToInt(keys, "rise_recoil_soon", 34));
        rise.press = std::max(0, ToInt(keys, "rise_press", 0));
        rise.pressNear = std::max(0.0f, ToFloat(keys, "rise_press_near", 200));
        rise.pressGap = std::max(1, ToInt(keys, "rise_press_gap", 8));
        rise.pressExit = std::max(0, ToInt(keys, "rise_press_exit", 30));
        rise.pressSoon = std::max(0, ToInt(keys, "rise_press_soon", 50));
        rise.pressPrior = std::max(0.01f, ToFloat(keys, "rise_press_prior", 4));
        rise.pressLost = ToFloat(keys, "rise_press_lost", 0.1f);
        rise.pressLow = ToFloat(keys, "rise_press_low", -0.05f);
        rise.pressHigh = std::max(rise.pressLow + 1e-6f, ToFloat(keys, "rise_press_high", 0.15f));
        rise.pressOpen = ToFloat(keys, "rise_press_open", 0.15f);
        rise.pressFree = std::min(1.0f, std::max(0.0f, ToFloat(keys, "rise_press_free", 0.34f)));
        rise.punishNear = std::max(0.0f, ToFloat(keys, "rise_recoil_punish_near", 48));
        rise.punishAt = std::max(0, ToInt(keys, "rise_recoil_punish_at", 22));
        // rise_recoil_punish: "byte,byte,..." (control bytes, hex or decimal)
        const std::string& bytes = keys["rise_recoil_punish"];
        for (size_t at = 0; at < bytes.size();) {
            size_t end = bytes.find(',', at);
            if (end == std::string::npos)
                end = bytes.size();
            int byte = (int)strtol(bytes.substr(at, end - at).c_str(), nullptr, 0), found = -1;
            for (size_t a = 0; a < table.size() && found < 0; a++)
                if (table[a] == byte)
                    found = (int)a;
            if (found < 0) {
                *error = "the agent's rise_recoil_punish names an input it has no action for";
                return false;
            }
            rise.punish.push_back(found);
            at = end + 1;
        }
    }

    // risk:1 (Risk)
    risk = Risk();
    if (versions.count("risk")) {
        if (frameSkip != 1 || delay <= 0) {
            *error = "the agent's raw specials by their accounts need it to decide every "
                     "frame, with a delay";
            return false;
        }
        // risk_moves: "action:prior,..." (the action in hex or decimal)
        const std::string& list = keys["risk_moves"];
        for (size_t at = 0; at < list.size();) {
            size_t end = list.find(',', at);
            if (end == std::string::npos)
                end = list.size();
            std::string item = list.substr(at, end - at);
            size_t colon = item.find(':');
            if (colon == std::string::npos || colon == 0 || colon + 1 >= item.size()) {
                *error = "the agent's risk_moves is not a list of action:prior";
                return false;
            }
            risk.moves.push_back((int)strtol(item.substr(0, colon).c_str(), nullptr, 0));
            risk.worth.push_back((float)atof(item.substr(colon + 1).c_str()));
            at = end + 1;
        }
        if (risk.moves.empty()) {
            *error = "the agent's risk module names no move";
            return false;
        }
        risk.plain.assign(table.size(), -1);
        for (size_t a = 0; a < table.size(); a++) {
            for (size_t b = 0; b < table.size(); b++) {
                if (table[b] == (table[a] & 0x0f))
                    risk.plain[a] = (int)b;
            }
            if (risk.plain[a] < 0) {
                *error = "the agent's risk module needs every direction without a button";
                return false;
            }
        }
        risk.on = true;
        risk.prior = std::max(0.01f, ToFloat(keys, "risk_prior", 4));
        risk.temperature = std::max(1.0f, ToFloat(keys, "risk_temperature", 75));
        risk.window = std::max(1, ToInt(keys, "risk_window", 180));
        risk.ahead = ToInt(keys, "risk_ahead", 0) != 0;
        risk.look = std::min(120, std::max(1, ToInt(keys, "risk_look", 10)));
        risk.lookDown = std::min(240, std::max(1, ToInt(keys, "risk_look_down", 50)));
        risk.decay = std::min(1.0f, std::max(0.0f, ToFloat(keys, "risk_decay", 0.7f)));
        // risk_jump: the jump's account (absent: none)
        float jump = ToFloat(keys, "risk_jump", NAN);
        if (!std::isnan(jump)) {
            risk.ground.assign(table.size(), -1);
            for (size_t a = 0; a < table.size(); a++) {
                for (size_t b = 0; b < table.size(); b++) {
                    if (table[b] == ((table[a] & 0xf0) | 0x01))
                        risk.ground[a] = (int)b;
                }
                if (risk.ground[a] < 0) {
                    *error = "the agent's jump account needs forward with every button";
                    return false;
                }
            }
            risk.jump = true;
            risk.jumpWorth = jump;
            risk.jumpPrior = std::max(0.01f, ToFloat(keys, "risk_jump_prior", 6));
            risk.jumpTemperature = std::max(1.0f, ToFloat(keys, "risk_jump_temperature", 100));
            risk.jumpWindow = std::max(1, ToInt(keys, "risk_jump_window", 130));
            risk.jumpNear = std::max(0.0f, ToFloat(keys, "risk_jump_near", 400));
            risk.jumpHold = std::max(0, ToInt(keys, "risk_jump_hold", 0));
        }
    }
    react = React();
    if (versions.count("react")) {
        if (frameSkip != 1 || delay <= 0) {
            *error = "the agent's reactions need it to decide every frame, with a delay";
            return false;
        }
        react.plain.assign(table.size(), -1);
        react.byBits.assign(256, -1);
        for (size_t a = 0; a < table.size(); a++) {
            if (react.byBits[table[a]] < 0)
                react.byBits[table[a]] = (int)a;
        }
        for (size_t a = 0; a < table.size(); a++) {
            react.plain[a] = react.byBits[table[a] & 0x0f];
            if (react.plain[a] < 0) {
                *error = "the agent's reactions need every direction without a button";
                return false;
            }
        }
        react.stand = react.byBits[0x02];
        react.idle = react.byBits[0x00];
        react.pressB = react.byBits[0x20];
        react.pressC = react.byBits[0x40];
        react.recover = ToInt(keys, "react_recover", 0) != 0;
        react.recoverNear = std::max(0.0f, ToFloat(keys, "react_recover_near", 130));
        react.recoverPrior = std::max(0.01f, ToFloat(keys, "react_recover_prior", 2));
        react.recoverWorth = ToFloat(keys, "react_recover_worth", 0);
        react.recoverBase = ToFloat(keys, "react_recover_base", -400);
        react.recoverTemperature = std::max(1.0f, ToFloat(keys, "react_recover_temperature", 200));
        react.recoverDecay = std::min(1.0f, std::max(0.0f, ToFloat(keys, "react_recover_decay", 0.7f)));
        react.recoverWindow = std::max(1, ToInt(keys, "react_recover_window", 240));
        react.recoverCaught = std::max(0.0f, ToFloat(keys, "react_recover_caught", 1500));
        // react_high: "character:move,move;character:move"
        const std::string& high = keys["react_high"];
        react.highMoves.assign(kCharacters, std::vector<int>());
        for (size_t at = 0; at < high.size();) {
            size_t end = high.find(';', at);
            if (end == std::string::npos)
                end = high.size();
            std::string item = high.substr(at, end - at);
            at = end + 1;
            size_t colon = item.find(':');
            int who = atoi(item.c_str());
            if (colon == std::string::npos || who < 0 || who >= kCharacters) {
                *error = "the agent's react_high is not a list of character:move,move";
                return false;
            }
            for (size_t k = colon + 1; k < item.size();) {
                size_t comma = item.find(',', k);
                if (comma == std::string::npos)
                    comma = item.size();
                react.highMoves[who].push_back((int)strtol(item.substr(k, comma - k).c_str(), nullptr, 0));
                k = comma + 1;
            }
            react.high = true;
        }
        react.grab = ToInt(keys, "react_grab", 0) != 0;
        if ((react.high && react.stand < 0) ||
            (react.grab && (react.pressB < 0 || react.pressC < 0 || react.idle < 0))) {
            *error = "the agent's reactions need actions that hold back, press B and C alone, "
                     "and hold nothing";
            return false;
        }
        react.on = true;
    }
    approach = Approach();
    if (versions.count("approach")) {
        if (frameSkip != 1 || delay <= 0) {
            *error = "the agent's way in needs it to decide every frame, with a delay";
            return false;
        }
        Approach& w = approach;
        for (size_t a = 0; a < table.size(); a++) {
            switch (table[a]) {
            case 0x01: w.forward = (int)a; break;
            case 0x02: w.back = (int)a; break;
            case 0x06: w.low = (int)a; break;
            case 0x04: w.down = (int)a; break;
            case 0x24: w.hit = (int)a; break;
            }
        }
        if (w.forward < 0 || w.back < 0 || w.low < 0 || w.down < 0 || w.hit < 0) {
            *error = "the agent's way in needs actions that hold forward, back, down-back and "
                     "down alone, and down with B";
            return false;
        }
        // approach_against: "character:move,move;character"
        const std::string& list = keys["approach_against"];
        w.against.assign(kCharacters, 0);
        w.moves.assign(kCharacters, std::vector<int>());
        for (size_t i = 0; i < list.size();) {
            size_t end = list.find(';', i);
            if (end == std::string::npos)
                end = list.size();
            std::string item = list.substr(i, end - i);
            size_t colon = item.find(':');
            char* rest = nullptr;
            long who = strtol(item.c_str(), &rest, 0);
            if (item.empty() || rest == item.c_str() || who < 0 || who >= kCharacters) {
                *error = "the agent's approach_against is not a list of character:move,move";
                return false;
            }
            w.against[who] = 1;
            for (size_t k = colon == std::string::npos ? item.size() : colon + 1; k < item.size();) {
                size_t comma = item.find(',', k);
                if (comma == std::string::npos)
                    comma = item.size();
                w.moves[who].push_back((int)strtol(item.substr(k, comma - k).c_str(), nullptr, 0));
                k = comma + 1;
            }
            i = end + 1;
            w.on = true;
        }
        if (!w.on) {
            *error = "the agent's way in names no character (approach_against)";
            return false;
        }
        w.far = std::max(0.0f, ToFloat(keys, "approach_far", 150));
        w.guard = ToFloat(keys, "approach_guard", 75);
        w.reach = std::max(0.0f, ToFloat(keys, "approach_reach", 85));
        w.range = std::max(0.0f, ToFloat(keys, "approach_range", 200));
        w.still = std::max(0.0f, ToFloat(keys, "approach_still", 80));
        w.until = std::max(1, ToInt(keys, "approach_until", 400));
        w.rest = std::max(0, ToInt(keys, "approach_rest", 60));
        w.crouch = ToInt(keys, "approach_crouch", 0) != 0;
    }
    return true;
}

namespace {

// A row of a layer times its input. Sixteen sums side by side, in single precision, added
// up in double at the end: a loop the compiler turns into vector instructions, where one
// running double sum is a chain it must keep in order (the network is two thirds of what
// a decision costs, and its own play on a plan's copy decides every frame: 45% of a
// plan's time before, measured 19 November). The sums are of a few hundred terms each,
// as the model's own arithmetic is (PyTorch's, single precision).
inline float Dot(const float* w, const float* x, int n)
{
    enum { kLanes = 16 };
    float lanes[kLanes] = {0};
    int i = 0;
    for (; i + kLanes <= n; i += kLanes) {
        for (int k = 0; k < kLanes; k++)
            lanes[k] += w[i + k] * x[i + k];
    }
    double sum = 0;
    for (int k = 0; k < kLanes; k++)
        sum += lanes[k];
    for (; i < n; i++)
        sum += (double)w[i] * x[i];
    return (float)sum;
}

} // namespace

void Net::Forward(const float* view, float* outputs) const
{
    auto apply = [](const Dense& d, const float* x, float* y) {
        for (int o = 0; o < d.out; o++)
            y[o] = Dot(&d.weight[(size_t)o * d.in], x, d.in) + d.bias[o];
    };
    std::vector<float> x, y;
    if (efzFeatures) {
        // python/efz_env/policy.py's EfzFeatures.forward.
        x.reserve(cont.size() + 4 * actionDim + 2 * charDim);
        for (size_t i = 0; i < cont.size(); i++) {
            float v = (view[cont[i]] - mean[i]) * scale[i];
            x.push_back(std::min(10.0f, std::max(-10.0f, v)));
        }
        auto index = [&](int column, int count) {
            long v = (long)nearbyintf(view[column]);
            return (int)std::min<long>(count - 1, std::max<long>(0, v));
        };
        auto append = [&](const std::vector<float>& table, int row, int dim) {
            x.insert(x.end(), table.begin() + (size_t)row * dim, table.begin() + (size_t)(row + 1) * dim);
        };
        int pairs[2][2] = {{selfAction, selfChar}, {oppAction, oppChar}};
        for (auto& pair : pairs) {
            int act = index(pair[0], actionVocab);
            int c = index(pair[1], characters);
            append(action, act, actionDim);
            append(ownAction, c * actionVocab + act, actionDim);
        }
        append(chr, index(selfChar, characters), charDim);
        append(chr, index(oppChar, characters), charDim);
    } else {
        x.assign(view, view + this->view);
        x.insert(x.end(), view + kObsDim, view + kObsDim + (width - this->view));
    }
    for (const Dense& d : layers) {
        y.resize(d.out);
        apply(d, x.data(), y.data());
        for (float& v : y)
            v = tanh ? tanhf(v) : std::max(0.0f, v);
        x.swap(y);
    }
    apply(out, x.data(), outputs);
}

void Policy::LogProbs(const float* view, float* out) const
{
    net_.Forward(view, out);
    int n = net_.Outputs();
    float most = *std::max_element(out, out + n);
    double sum = 0;
    for (int a = 0; a < n; a++)
        sum += exp((double)out[a] - most);
    float logSum = (float)(most + log(sum));
    for (int a = 0; a < n; a++)
        out[a] -= logSum;
}

// combo_net.NetPlanner.plan: of the routes redteam's route_pool takes (the whole routes of
// the starter, by the library's order; those landed on this opponent first if it was kept
// per victim; long enough to be played from `offset`; the first per_start), the one it
// says deals the most, if that is more than its own play by the margin.
int Policy::Choose(const float* in, int starter, int offset, std::vector<float>* values) const
{
    values->assign(chooser.net.Outputs(), 0.0f);
    if (chooser.Empty())
        return -1;
    chooser.net.Forward(in, values->data());
    for (float& v : *values)
        v *= 1000.0f;
    float own = values->back();
    auto it = routes.byStarter.find(starter);
    if (it == routes.byStarter.end())
        return -1;
    std::vector<int> order = it->second;
    if (routes.byVictim) {
        int victim = (int)nearbyintf(in[kOppCharacter]);
        std::stable_partition(order.begin(), order.end(),
                              [&](int r) { return routes.list[r].opponent == victim; });
    }
    int best = -1, taken = 0;
    for (int r : order) {
        if ((int)routes.list[r].size <= offset)
            continue;
        if (taken++ >= chooser.perStart)
            break;
        if (best < 0 || (*values)[r] > (*values)[best])
            best = r;
    }
    return best >= 0 && (*values)[best] > own + chooser.margin ? best : -1;
}

Player::Player(const Policy* policy, uint64_t seed) : policy_(policy), rng_(seed)
{
    seen_.assign((size_t)(policy->delay + 1) * kObsDim, 0.0f);
    inputs_.assign((size_t)policy->history * kInputFeatures, 0.0f);
    in_.assign((size_t)kObsDim + inputs_.size(), 0.0f);
    probs_.assign(policy->Actions(), 0.0f);
    riskCount_.assign(policy->risk.moves.size(), 0.0);
    riskTotal_.assign(policy->risk.moves.size(), 0.0);
    Reset();
}

void Player::StopCombo()
{
    held_ = 0;
    last_ = -1;
    bytes_ = 0;
    queue_.clear();
    queueOwn_.clear();
    pending_ = pendingFirst_ = false;
    route_.clear();
    routeAt_ = 0;
    routeOn_ = false;
    kept_.clear();
    planned_ = false;
    hitMove_ = hitAge_ = 0;
    prevHits_ = 0;
    if (planner_)
        planner_->Cancel();
}

void Player::Reset()
{
    // (a fall followed into the match's end is counted from the last frame it was given,
    // before that frame is let go of)
    if (recOpen_ && !fresh_)
        ReactLast();
    fresh_ = true;
    std::fill(inputs_.begin(), inputs_.end(), 0.0f);
    prev_ = 0;
    pushed_ = false;
    StopCombo();
    stats_ = RouteStats();
    wasDown_ = okiWanted_ = okiPending_ = okiOn_ = pressPending_ = false;
    throwWanted_ = throwPending_ = false;
    air_ = OkiStats();
    okiRoute_.clear();
    pressRest_.clear();
    okiAt_ = 0;
    nowAct_ = -1;
    nowFrame_ = 0;
    oki_ = OkiStats();
    press_ = OkiStats();
    if (mix_)
        mix_->Cancel();
    if (counted_) { // the match's end: the same opponent next, what it showed older
        counts_.End(policy_->mix.decay);
        counted_ = false;
    }
    // (rise.py's reset with carry: the counts older)
    riseDown_ = riseMet_ = riseDrawn_ = riseVeto_ = false;
    riseHolding_ = riseQuiet_ = 0;
    riseRg_ = false;
    riseAnswer_ = riseLet_ = riseFirst_ = 0;
    riseClear_ = -1;
    recoilWatch_ = 0;
    riseMine_ = punishOn_ = false;
    pressLeft_ = pressFar_ = pressWatch_ = 0;
    pressHeld_ = pressExit_ = pressCounted_ = false;
    pressSince_ = 10000;
    if (risen_) { // (once a match: a fight's end and the next one's start both come here)
        riseSeen_ *= policy_->rise.decay;
        riseOn_ *= policy_->rise.decay;
        recoilSeen_ *= policy_->rise.decay;
        recoilOn_ *= policy_->rise.decay;
        pressSeen_ *= policy_->rise.decay;
        pressOn_ *= policy_->rise.decay;
        pressHolds_ *= policy_->rise.decay;
        pressOpened_ *= policy_->rise.decay;
        risen_ = false;
    }
    rise_ = RiseStats();
    // (risk.py's reset with carry)
    riskDrawn_ = riskOpen_ = -1;
    jumpOpen_ = false;
    jumpDrawnAt_ = jumpStoppedAt_ = -1000;
    if (risked_) {
        for (size_t k = 0; k < riskCount_.size(); k++) {
            riskCount_[k] *= policy_->risk.decay;
            riskTotal_[k] *= policy_->risk.decay;
        }
        jumpCount_ *= policy_->risk.decay;
        jumpTotal_ *= policy_->risk.decay;
        risked_ = false;
    }
    risks_ = RiskStats();
    fallOn_ = fallStop_ = fallNear_ = fallFollowed_ = recSeen_ = recOpen_ = recCaught_ = false;
    grabLevel_ = -1;
    grabLast_ = -1;
    for (int k = 0; k < 4; k++)
        grabGuess_[k] = -1;
    recQuiet_ = 0;
    if (reacted_) {
        for (int k = 0; k < 2; k++) {
            recCount_[k] *= policy_->react.recoverDecay;
            recTotal_[k] *= policy_->react.recoverDecay;
        }
        for (int k = 0; k < 4; k++) {
            grabA_[k] *= 0.7;
            grabB_[k] *= 0.7;
        }
        reacted_ = false;
    }
    reacts_ = ReactStats();
    wayOn_ = false;
    wayAt_ = wayPress_ = wayRest_ = 0;
    ways_ = ApproachStats();
}

namespace {

const int kRoundOver = 3, kDx = 4, kSelfHp = 8, kOppHp = 40, kSelfAct = 18, kOppAir = 71;
const int kSelfAir = 39, kSelfUntech = 29;
const int kOppY = 46, kOppVy = 48;
const int kOppHitstun = 52;
const int kRiskAgain = 12; // steps in which the same move tried again is the same press
const int kRiskCame = 24;  // steps after the agent could see the move in which it must

// Forward and back as the screen's right and left.
uint8_t RiskScreen(uint8_t bits, int facing)
{
    if (facing < 0)
        bits = (uint8_t)((bits & ~3) | (bits & 1) << 1 | (bits & 2) >> 1);
    return bits;
}

const int kFirstOwnMove = 0xc8; // a character's own moves from here (src/efz.h)
const float kHp = 9999.0f, kPixels = 640.0f;

} // namespace

void Player::Queue(const std::vector<int>& actions, size_t planned, size_t own)
{
    queue_.assign(actions.begin(), actions.end());
    queueOwn_.assign(actions.size(), false);
    for (size_t k = planned; k < own && k < actions.size(); k++)
        queueOwn_[k] = true;
}

// rise.py's Rise.recoil_chance.
double Player::RecoilChance() const
{
    const Rise& r = policy_->rise;
    double rate = ((double)r.recoilPrior * r.recoilCounter + recoilOn_) / (r.recoilPrior + recoilSeen_);
    return std::min(1.0, std::max(0.0, (rate - r.recoilLow) / ((double)r.recoilHigh - r.recoilLow)));
}

// rise.py's Rise.press_chance.
double Player::PressChance() const
{
    const Rise& r = policy_->rise;
    double rate = ((double)r.pressPrior * r.pressLost + pressOn_) / (r.pressPrior + pressSeen_);
    rate -= ((double)r.pressPrior * r.pressOpen + pressOpened_) / (r.pressPrior + pressHolds_);
    double chance = std::min(1.0, std::max(0.0, (rate - r.pressLow) / ((double)r.pressHigh - r.pressLow)));
    return std::min(chance, 1.0 - (double)r.pressFree);
}

// rise.py's Rise.pressed: the strings, the held one's steps, and what came of the exits.
void Player::PressWatch(const float* v, int a, bool down)
{
    const Rise& r = policy_->rise;
    auto reacting = [](int x) { return x >= 0x32 && x < 0x7a; }; // hit, down, or thrown
    int theirs = (int)nearbyintf(v[kOppAction]);
    bool hit = reacting(a), over = down || v[kRoundOver] != 0;
    bool guard = ((a >= 0x96 && a <= 0x9c) || (a >= 0xa8 && a <= 0xaa)) && !(v[kSelfAir] > 0);
    if (pressWatch_ > 0) { // an exit: caught, or not
        if (hit) {
            pressOn_ += 1;
            rise_.exitsCaught++;
            pressWatch_ = 0;
        } else if (reacting(theirs) && !over) {
            pressOn_ -= 1;
            rise_.exitsWon++;
            pressWatch_ = 0;
        } else if (guard || over) {
            pressWatch_ = 0;
        } else {
            pressWatch_--;
        }
    }
    if (hit && pressHeld_ && !pressCounted_ && pressSince_ <= r.press) {
        pressCounted_ = true; // hit or thrown in a held string: what holding cost
        pressOpened_ += 1;
        rise_.holdsOpened++;
    }
    if (guard && !over) {
        if (pressSince_ > r.press) { // a new string: held or not, by the ones before
            pressHeld_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < PressChance();
            pressExit_ = pressCounted_ = false;
            pressHolds_ += pressHeld_;
            rise_.strings++;
            rise_.stringsHeld += pressHeld_;
        }
        pressSince_ = 0;
        if (pressHeld_) {
            pressLeft_ = r.press;
            pressFar_ = 0;
        }
        return;
    }
    pressSince_ = std::min(pressSince_ + 1, 10000);
    if (pressLeft_ > 0) {
        pressLeft_--;
        bool far = fabsf(v[kDx]) * kPixels > r.pressNear;
        pressFar_ = far ? pressFar_ + 1 : 0;
        if (over || hit || reacting(theirs) || pressFar_ >= r.pressGap)
            pressLeft_ = 0;
    } else if (pressSince_ <= r.pressExit && !pressExit_ && !over && !hit &&
               (a >= kFirstOwnMove || v[kSelfAir] > 0)) {
        pressExit_ = true; // it left its guard: a move, or a jump
        pressSeen_ += 1;
        pressWatch_ = r.pressSoon;
        rise_.exits++;
    }
}

// rise.py's Rise.guard_chance.
double Player::RiseChance() const
{
    const Rise& r = policy_->rise;
    double rate = ((double)r.prior * r.meaty + riseOn_) / (r.prior + riseSeen_);
    return std::min(1.0, std::max(0.0, (rate - r.low) / ((double)r.high - r.low)));
}

void Player::SetRisk(World* world, int side)
{
    riskWorld_ = policy_->risk.on ? world : nullptr;
    riskSide_ = side;
}

// risk.py's Risk.chance.
double Player::RiskChance(int move) const
{
    const Risk& r = policy_->risk;
    if (move < 0 || move >= (int)r.moves.size() || riskCount_.size() != r.moves.size())
        return 0;
    double worth = (r.prior * r.worth[move] + riskTotal_[move]) / (r.prior + riskCount_[move]);
    return 1.0 / (1.0 + exp(std::min(50.0, std::max(-50.0, worth / r.temperature))));
}

// risk.py's Risk.starts: the press, then nothing, on the game as it is; the first action
// the agent was not in that is a move with an account.
int Player::RiskStarts(const float* view, int action)
{
    const Risk& r = policy_->risk;
    World* w = riskWorld_;
    if (!w || action < 0 || action >= (int)policy_->table.size())
        return -1;
    int was = (int)nearbyintf(view[kSelfAct]);
    int frames = was >= 0x60 && was <= 0x63 ? r.lookDown : r.look;
    uint8_t bits = policy_->table[action];
    int found = -1;
    float seen[kObsDim];
    w->Enter();
    w->Save(&riskSnap_);
    for (int k = 0; k < frames && found < 0; k++) {
        uint8_t input[2] = {0, 0};
        input[riskSide_] = RiskScreen(bits, w->Facing(riskSide_));
        if (!w->Step(input))
            break;
        bits = 0;
        w->View(riskSide_, seen);
        int a = (int)nearbyintf(seen[kSelfAct]);
        if (a == was)
            continue;
        for (size_t m = 0; m < r.moves.size(); m++) {
            if (r.moves[m] == a)
                found = (int)m;
        }
    }
    w->Load(riskSnap_);
    w->Leave();
    return found;
}

// risk.py's Risk.settle: the followed use's swing into its move's account.
void Player::RiskSettle()
{
    int move = riskOpen_;
    riskOpen_ = -1;
    if (move < 0 || !riskCame_)
        return;
    const float* v = in_.data();
    double mine = std::max(0.0f, riskHp_ - v[kSelfHp] * kHp);
    double theirs = std::max(0.0f, riskOppHp_ - v[kOppHp] * kHp);
    riskCount_[move] += 1;
    riskTotal_[move] += theirs - mine;
}

// risk.py's Risk.jump_worth, jump_chance.
double Player::JumpWorth() const
{
    const Risk& r = policy_->risk;
    return ((double)r.jumpPrior * r.jumpWorth + jumpTotal_) / (r.jumpPrior + jumpCount_);
}

double Player::JumpChance() const
{
    const Risk& r = policy_->risk;
    if (!r.jump)
        return 0;
    return 1.0 / (1.0 + exp(std::min(50.0, std::max(-50.0, JumpWorth() / r.jumpTemperature))));
}

// risk.py's Risk.jump_settle.
void Player::JumpSettle()
{
    bool open = jumpOpen_;
    jumpOpen_ = false;
    if (!open || !jumpCame_)
        return;
    const float* v = in_.data();
    double mine = std::max(0.0f, jumpHp_ - v[kSelfHp] * kHp);
    double theirs = std::max(0.0f, jumpOppHp_ - v[kOppHp] * kHp);
    jumpCount_ += 1;
    jumpTotal_ += theirs - mine;
}

// risk.py's Risk.jumping: its own play's jump at the opponent, or stopped by the jump's
// account the same buttons with forward alone. view: the game as it is.
int Player::JumpAct(const float* view, int action)
{
    const Risk& r = policy_->risk;
    const float* v = in_.data();
    int self = (int)nearbyintf(view[kSelfAct]);
    bool free = self <= 9 || self == 0xe || self == 0xf || self == 0x10;
    if (view[kSelfAir] > 0 || !free || fabsf(v[kDx]) * kPixels > r.jumpNear ||
        (v[kOppHitstun] > 0 && !IsGuard((int)nearbyintf(v[kOppAction]))))
        return action;
    bool again = riskT_ - jumpDrawnAt_ <= kRiskAgain ||
                 (jumpStop_ && riskT_ - jumpStoppedAt_ <= r.jumpHold); // (a stop that lasts)
    if (!again) {
        jumpStop_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < JumpChance();
        risks_.jumps++;
        (jumpStop_ ? risks_.jumpsStopped : risks_.jumpsLet)++;
        if (jumpStop_)
            jumpStoppedAt_ = riskT_;
    }
    jumpDrawnAt_ = riskT_;
    if (jumpStop_)
        return r.ground[action];
    if (!again) {
        JumpSettle();
        jumpOpen_ = true;
        jumpAge_ = 0;
        jumpCame_ = false;
        jumpHp_ = v[kSelfHp] * kHp;
        jumpOppHp_ = v[kOppHp] * kHp;
    }
    return action;
}

// risk.py's Risk.watch.
void Player::RiskWatch()
{
    const Risk& r = policy_->risk;
    const float* v = in_.data();
    riskT_++;
    risked_ = true;
    if (jumpOpen_) {
        jumpAge_++;
        if (!jumpCame_ && v[kSelfAir] > 0) {
            jumpCame_ = true;
            risks_.jumpsCame++;
        }
        if (!jumpCame_ && jumpAge_ > policy_->delay + kRiskCame)
            jumpOpen_ = false; // (the press started no jump it saw)
        else if (v[kRoundOver] != 0 || jumpAge_ >= r.jumpWindow)
            JumpSettle();
    }
    if (riskOpen_ < 0)
        return;
    riskAge_++;
    if (!riskCame_ && (int)nearbyintf(v[kSelfAct]) == r.moves[riskOpen_]) {
        riskCame_ = true;
        risks_.came++;
    }
    if (!riskCame_ && riskAge_ > policy_->delay + kRiskCame)
        riskOpen_ = -1; // (the press started nothing it saw)
    else if (v[kRoundOver] != 0 || riskAge_ >= r.window)
        RiskSettle();
}

// risk.py's Risk.act, for a step that is its own play's: `action` or, stopped, the same
// direction with no button. view: the game as it is.
int Player::RiskAct(const float* view, int action)
{
    const Risk& r = policy_->risk;
    const float* v = in_.data();
    if (r.jump && (policy_->table[action] & 0x0f) == 0x09 && v[kRoundOver] == 0)
        action = JumpAct(view, action); // (up and forward: its jump at the opponent)
    if (!riskWorld_ || (policy_->table[action] & 0xf0) == 0 || v[kRoundOver] != 0)
        return action;
    if (v[kOppHitstun] > 0 && !IsGuard((int)nearbyintf(v[kOppAction])))
        return action; // (a combo it has seen)
    int move = RiskStarts(view, action);
    if (move < 0)
        return action;
    bool again = riskDrawn_ == move && riskT_ - riskDrawnAt_ <= kRiskAgain;
    if (!again) {
        riskStop_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < RiskChance(move);
        risks_.seen++;
        (riskStop_ ? risks_.stopped : risks_.let)++;
    }
    riskDrawn_ = move;
    riskDrawnAt_ = riskT_;
    if (riskStop_)
        return r.plain[action];
    if (!again) { // followed from its first press (a use still followed ends here)
        RiskSettle();
        riskOpen_ = move;
        riskAge_ = 0;
        riskCame_ = false;
        riskHp_ = v[kSelfHp] * kHp;
        riskOppHp_ = v[kOppHp] * kHp;
    }
    return action;
}

// EX Nanase's grab (src/efz.h: her number, the hold, the follow-ups that read a press,
// those that say which she chose, the escape).
const int kExNanase = 12;
const int kGrabHold = 0xfe, kGrabFollowA = 0xff, kGrabFollowB = 0xfb, kGrabEscaped = 0x102;
const int kGrabFollowAA = 0x12c, kGrabFollowAB = 0x132;
// Her states that read a press (the hold on its sprite frame 2, each follow-up that has
// one after it), and what follows each: by her A, by her B.
const int kGrabReads[4] = {kGrabHold, kGrabFollowA, kGrabFollowAA, kGrabFollowAB};
const int kGrabThenA[4] = {kGrabFollowA, kGrabFollowAA, 0x12e, 0x13e};
const int kGrabThenB[4] = {kGrabFollowB, kGrabFollowAB, 0x133, 0x13f};
const int kGrabPresses = 4; // presses a state: the first one in its window is the one read
const int kSelfRounds = 32, kOppRounds = 64;

int GrabLevel(const float* v)
{
    if ((int)nearbyintf(v[kOppCharacter]) != kExNanase)
        return -1;
    int opp = (int)nearbyintf(v[kOppAction]);
    for (int k = 0; k < 4; k++) {
        if (opp == kGrabReads[k])
            return k;
    }
    return -1;
}
const int kAirRecoveries[2] = {0x9d, 0x9e};

bool AirHitReaction(const float* v)
{
    int a = (int)nearbyintf(v[kSelfAct]);
    return a >= 0x32 && a < 0x60 && v[kSelfAir] > 0;
}

double Player::RecoverWorth(int arm) const
{
    const React& r = policy_->react;
    double prior = arm ? r.recoverBase : r.recoverWorth;
    double count = r.recoverPrior + recCount_[arm], total = r.recoverPrior * prior + recTotal_[arm];
    if (recOpen_ && recCaught_ && recArm_ == arm) { // (the one being followed, hit in already)
        count += 1;
        total -= std::max((double)r.recoverCaught, recLost_);
    }
    return total / count;
}

double Player::RecoverStop() const
{
    const React& r = policy_->react;
    if (!r.recover)
        return 0;
    double x = (RecoverWorth(0) - RecoverWorth(1)) / r.recoverTemperature;
    return 1.0 / (1.0 + exp(std::min(50.0, std::max(-50.0, x))));
}

bool Player::HighSeen(const float* v) const
{
    const React& r = policy_->react;
    if (!r.high || v[kOppAir] > 0)
        return false;
    int who = (int)nearbyintf(v[kOppCharacter]), a = (int)nearbyintf(v[kOppAction]);
    if (who < 0 || who >= (int)r.highMoves.size())
        return false;
    for (int m : r.highMoves[who]) {
        if (m == a)
            return true;
    }
    return false;
}

// What it sees (in_), counted: its recoveries' account, her follow-ups.
void Player::ReactWatch()
{
    const React& r = policy_->react;
    const float* v = in_.data();
    reacted_ = true;
    int self = (int)nearbyintf(v[kSelfAct]);
    if (r.recover) {
        double theirs = 0;
        if (recOpen_) {
            // (the window is of steps that are its own to play: a fall not recovered
            // from is down for a hundred frames and more before the opponent's okizeme
            // begins, and a recovery hit out of is in the combo)
            recAge_ += !(self >= 0x32 && self <= 0x79);
            recSteps_++;
            recLost_ = std::max(0.0f, recHp_ - v[kSelfHp] * kHp);
            theirs = std::max(0.0f, recOppHp_ - v[kOppHp] * kHp);
            if (!recCaught_ && recLost_ > 1 && theirs <= 0) { // hit before it hit
                recCaught_ = true;
                reacts_.recoveriesCaught += recArm_ == 0;
            }
        }
        bool rec = self == kAirRecoveries[0] || self == kAirRecoveries[1];
        bool falling = AirHitReaction(v);
        int arm = -1;
        if (rec && !recSeen_) {
            if (fallNear_) // a recovery out of a fall near the opponent
                arm = 0;
            fallOn_ = fallStop_ = fallFollowed_ = false; // (hit out of it: a new fall, drawn for anew)
        } else if (falling && fallStop_ && !fallFollowed_ && v[kSelfUntech] <= 0) {
            arm = 1; // a fall stopped, on the first frame it could have recovered on
            fallFollowed_ = true;
        }
        if (v[kRoundOver] != 0 || recQuiet_ > 0)
            arm = -1;
        if (recQuiet_ > 0)
            recQuiet_--;
        // (followed until its window is over, or the next one begins)
        if (recOpen_ && (v[kRoundOver] != 0 || recAge_ >= r.recoverWindow ||
                         recSteps_ >= 3 * r.recoverWindow || arm >= 0)) {
            recCount_[recArm_] += 1;
            recTotal_[recArm_] += theirs - recLost_;
            recOpen_ = false;
        }
        if (arm >= 0) {
            recOpen_ = true;
            recArm_ = arm;
            recAge_ = recSteps_ = 0;
            recCaught_ = false;
            recLost_ = 0;
            recHp_ = v[kSelfHp] * kHp;
            recOppHp_ = v[kOppHp] * kHp;
            (arm ? reacts_.stops : reacts_.recoveries)++;
        }
        recSeen_ = rec;
        if (!falling && !rec)
            fallOn_ = fallStop_ = fallNear_ = fallFollowed_ = false;
    }
    if (r.grab) {
        int opp = (int)nearbyintf(v[kOppAction]);
        bool hers = (int)nearbyintf(v[kOppCharacter]) == kExNanase;
        if (hers && opp != grabLast_) {
            for (int k = 0; k < 4; k++) { // what she did after a state that read a press
                if (grabLast_ != kGrabReads[k])
                    continue;
                if (opp == kGrabThenA[k])
                    grabA_[k] += 1;
                if (opp == kGrabThenB[k])
                    grabB_[k] += 1;
                // (escaped: the follow-up was the one its button answers)
                if (opp == kGrabEscaped && grabGuess_[k] >= 0)
                    (grabGuess_[k] ? grabB_[k] : grabA_[k]) += 1;
            }
            if (opp == kGrabEscaped)
                reacts_.grabEscapes++;
        }
        grabLast_ = hers ? opp : -1;
    }
}

// The match over in a fall it followed: what the last frame it was given had.
void Player::ReactLast()
{
    const float* last = seen_.data();
    recCount_[recArm_] += 1;
    recTotal_[recArm_] += std::max(0.0, (double)recOppHp_ - last[kOppHp] * kHp) -
                          std::max(recLost_, (double)recHp_ - last[kSelfHp] * kHp);
    recOpen_ = false;
}

// A round over between two of its steps (the KO's frames are not its to play, and by
// the next round it has seen them): the fall it follows ends there, with the HP of the
// last frame before and all the loser's. The round is over when a score has changed, or
// when HP have come back with none changed: a double KO at match point, which the game
// scores for neither (src/scene3.cpp's CheckKo), and both lost all they had. (A double KO
// that the game scores for the one behind counts the other's HP whole and the scorer's
// as the last frame had them.)
void Player::ReactRound()
{
    const float* now = seen_.data();
    const float* before = seen_.data() + kObsDim;
    bool lost = now[kOppRounds] > before[kOppRounds] + 0.5f;
    bool won = now[kSelfRounds] > before[kSelfRounds] + 0.5f;
    if (!lost && !won) {
        const float back = 0.2f; // (of all its HP, in one step: no move gives that back)
        if (!(now[kSelfHp] > before[kSelfHp] + back || now[kOppHp] > before[kOppHp] + back))
            return;
        lost = won = true;
    }
    if (recOpen_) {
        double mine = lost ? recHp_ : std::max(recLost_, (double)recHp_ - before[kSelfHp] * kHp);
        double theirs = won ? recOppHp_ : std::max(0.0, (double)recOppHp_ - before[kOppHp] * kHp);
        recCount_[recArm_] += 1;
        recTotal_[recArm_] += theirs - mine;
        recOpen_ = false;
    }
    recQuiet_ = policy_->delay + 1; // (the views it has yet to see are the round before's)
    fallOn_ = fallStop_ = fallNear_ = fallFollowed_ = false;
}

int Player::ReactAct(int action, bool own)
{
    const React& r = policy_->react;
    const float* v = in_.data();
    if (r.grab) {
        // Each state of hers that reads a press is guessed for anew, when it sees it:
        // the first press in the state's window is the one read, so it presses a few
        // times and then nothing, and the next state's window finds it not pressing.
        int level = GrabLevel(v);
        if (level != grabLevel_) {
            grabLevel_ = level;
            if (level >= 0) {
                double b = (grabB_[level] + 1) / (grabA_[level] + grabB_[level] + 2);
                grabPressB_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < b;
                grabGuess_[level] = grabPressB_;
                grabStep_ = 0;
                if (level == 0) {
                    for (int k = 1; k < 4; k++)
                        grabGuess_[k] = -1;
                    reacts_.grabs++;
                    reacts_.grabB += grabPressB_;
                }
            }
        }
        if (level >= 0) {
            // (the hold reads on its sprite frame 2 alone)
            if (level == 0 && v[kOppFrame] < 1.5f)
                return r.idle;
            int k = grabStep_++;
            return k < 2 * kGrabPresses && k % 2 == 0 ? (grabPressB_ ? r.pressB : r.pressC) : r.idle;
        }
    }
    uint8_t bits = policy_->table[action];
    if (r.recover && AirHitReaction(v) && v[kRoundOver] == 0) {
        if (!fallOn_) { // drawn for once a fall, as it sees it begin
            fallOn_ = true;
            fallNear_ = fabsf(v[kDx]) * kPixels <= r.recoverNear;
            fallStop_ = fallNear_ &&
                        std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < RecoverStop();
            if (fallNear_) {
                reacts_.falls++;
                reacts_.fallsStopped += fallStop_;
            }
        } else if (!fallStop_ && !fallNear_ && fabsf(v[kDx]) * kPixels <= r.recoverNear) {
            // (the opponent came near in the fall: drawn for then)
            fallNear_ = true;
            fallStop_ = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < RecoverStop();
            reacts_.falls++;
            reacts_.fallsStopped += fallStop_;
        }
        if (fallStop_ && (bits & 0xf0))
            return r.plain[action];
    }
    if (r.high && own && (bits == 0x02 || bits == 0x06)) {
        const int delay = policy_->delay;
        const int s = policy_->rise.sight > 0 ? std::min(policy_->rise.sight, delay) : delay;
        if (HighSeen(seen_.data() + (size_t)s * kObsDim)) {
            reacts_.highSteps++;
            return r.stand;
        }
    }
    return action;
}

// Pixels to the nearest of the opponent's objects that can still hit, where it should be
// by now: its place in the late view (observe.cpp's WriteObjects: from the viewer, / 320)
// carried on by its speed (an object moves 3 pixels a step for each 1 of its vx, which the
// view has / 20: 60 a step) less the agent's own steps since. kNoShot: none coming.
const float kNoShot = 1e9f;
const float kObjectPixels = 320.0f, kObjectSpeed = 60.0f, kShotPassed = 20.0f;
const int kSelfX = 13, kOppX = 45, kOppHits = 62, kIntro = 2;
const int kOppObjects = kGlobalFeatures + 2 * kPlayerFeatures + kObjects * kObjectFeatures;

float Player::ShotNear(const float* view) const
{
    const Approach& w = policy_->approach;
    const float* seen = in_.data();
    float moved = (view[kSelfX] - seen[kSelfX]) * 320.0f;
    // (an object's speed is along its own facing: from the opponent to the agent)
    float way = seen[kDx] > 0 ? -1.0f : 1.0f;
    float best = kNoShot;
    for (int k = 0; k < kObjects; k++) {
        const float* o = seen + kOppObjects + k * kObjectFeatures;
        if (!(o[0] > 0 && o[5] > 0))
            continue;
        float rel = o[1] * kObjectPixels + way * policy_->delay * o[3] * kObjectSpeed - moved;
        bool still = fabsf(o[3]) < 0.01f;
        if (still && fabsf(rel) > w.still) // (pillars stand where they rise)
            continue;
        // (one that has passed the agent by now is no longer coming)
        float going = way * (o[3] > 0 ? 1.0f : o[3] < 0 ? -1.0f : 0.0f);
        if (!still && fabsf(rel) > kShotPassed && (rel > 0 ? 1.0f : -1.0f) == going)
            continue;
        best = std::min(best, fabsf(rel));
    }
    return best;
}

// The step's action with its way in: the walk's, or `action` (its own play's, a plan's;
// own: the step is its own play's).
int Player::ApproachAct(const float* view, int action, bool own)
{
    const Approach& w = policy_->approach;
    const float* seen = in_.data();
    int who = (int)nearbyintf(seen[kOppCharacter]);
    if (who < 0 || who >= (int)w.against.size() || !w.against[who])
        return action;
    int self = (int)nearbyintf(view[kSelfAct]), opp = (int)nearbyintf(seen[kOppAction]);
    float d = fabsf(seen[kOppX] - view[kSelfX]) * 320.0f; // to where the opponent was seen
    bool down = self >= 0x60 && self <= 0x63;
    // (its own hit as it sees it, delay steps late: the press is not confirmed at once)
    bool free = view[kSelfHitstun] == 0 && view[kSelfAir] == 0 && seen[kComboHits] == 0 &&
                view[kOppHits] == 0 && view[kIntro] == 0 && view[kRoundOver] == 0 && !down;
    if (!wayOn_) {
        if (wayRest_ > 0)
            wayRest_--;
        bool ready = self <= 0x9 || self == 0xe || self == 0xf || self == 0x10 || // free,
                     (self >= 0x96 && self <= 0x9c) || (self >= 0xa8 && self <= 0xaa); // a guard
        // (it begins on a step of its own play: not over a plan's inputs or a rising's guard)
        if (!(wayRest_ == 0 && own && free && ready && d >= w.far && seen[kOppHitstun] == 0 &&
              !(opp >= 0x60 && opp <= 0x63)))
            return action;
        wayOn_ = true;
        wayAt_ = wayPress_ = 0;
        ways_.begun++;
    }
    wayAt_++;
    if (!free || wayAt_ > w.until) {
        ways_.hit += view[kSelfHitstun] > 0;
        wayOn_ = false;
        wayRest_ = w.rest;
        return action;
    }
    ways_.steps++;
    if (wayPress_ > 0) { // the low B, pressed three times
        if (++wayPress_ > 6) {
            ways_.pressed++;
            wayOn_ = false;
            wayRest_ = w.rest;
            return action;
        }
        return wayPress_ % 2 ? w.hit : w.down;
    }
    bool sent = false; // the opponent seen in a move that sends shots
    for (int m : w.moves[who])
        sent = sent || m == opp;
    if (ShotNear(view) <= w.guard || (sent && d <= w.range)) {
        ways_.guarded++;
        return w.crouch ? w.low : w.back;
    }
    if (d <= w.reach) {
        wayPress_ = 1;
        return w.hit;
    }
    return w.forward;
}

// rise.py's Rise.watch, the guard's part: from what it sees (in_), a knockdown noted,
// the attacker on it noted, and as it sees itself up whether the attacker is in a move.
void Player::RiseWatch()
{
    const Rise& r = policy_->rise;
    const float* v = in_.data();
    int a = (int)nearbyintf(v[kSelfAct]);
    bool down = a >= 0x60 && a <= 0x63;
    risen_ = true;
    if (down && !riseDown_) {
        rise_.knockdowns++;
        riseMet_ = riseDrawn_ = riseVeto_ = false;
    }
    if (down) {
        float d = fabsf(v[kDx]) * kPixels;
        if ((int)nearbyintf(v[kOppAction]) >= kFirstOwnMove || d < r.near ||
            (v[kOppAir] > 0 && d <= r.fly))
            riseMet_ = true;
    }
    if (riseHolding_ > 0) { // up and guarding on: until the attacker has let up
        riseHolding_--;
        bool going = (int)nearbyintf(v[kOppAction]) >= kFirstOwnMove ||
                     (v[kOppAir] > 0 && fabsf(v[kDx]) * kPixels <= r.fly);
        riseQuiet_ = going ? 0 : riseQuiet_ + 1;
        if (down || v[kRoundOver] != 0 || v[kSelfHitstun] > 0 || (a >= 0x32 && a < 0x60) ||
            riseQuiet_ >= r.gap)
            riseHolding_ = 0;
    }
    if (r.recoil > 0) { // its move recoil-guarded, as it sees it
        int theirs = (int)nearbyintf(v[kOppAction]);
        bool rg = theirs >= 0xa8 && theirs <= 0xaa;
        if (recoilWatch_ > 0) { // its recoil guard followed by a move of its own, soon
            if (theirs >= kFirstOwnMove || v[kSelfHitstun] > 0 || (a >= 0x32 && a < 0x60)) {
                recoilOn_ += 1;
                recoilWatch_ = 0;
            } else {
                recoilWatch_--;
            }
        }
        if (riseAnswer_ > 0) {
            bool free = (theirs <= 9 || theirs == 0xe || theirs == 0xf || theirs == 0x10) &&
                        !(v[kOppAir] > 0);
            riseLet_ = free ? riseLet_ + 1 : 0;
            bool guards = (a >= 0x96 && a <= 0x9c) || (a >= 0xa8 && a <= 0xaa);
            if (guards && !r.recoilLet) { // its guard touched: on, through the string
                riseAnswer_ = r.recoil;
                riseFirst_ = 0;
            }
            if (down || v[kRoundOver] != 0 || v[kSelfHitstun] > 0 || (a >= 0x32 && a < 0x60) ||
                (guards && r.recoilLet) || riseLet_ >= r.recoilGap)
                riseAnswer_ = 0;
        }
        bool mine = a == 0xa8 || a == 0xa9; // its own recoil guard, on the ground
        if (punishOn_ && (down || v[kRoundOver] != 0 || v[kSelfHitstun] > 0 || (a >= 0x32 && a < 0x60)))
            punishOn_ = false;
        if (mine && !riseMine_ && !r.punish.empty() && !punishOn_ && v[kRoundOver] == 0 &&
            !(v[kOppAir] > 0) && theirs >= kFirstOwnMove && fabsf(v[kDx]) * kPixels <= r.punishNear) {
            int wait = r.punishAt - (int)r.punish.size() + 1 - policy_->delay; // the guard's steps before them
            if (wait >= 0) {
                punishOn_ = true;
                punishWait_ = wait;
                punishStep_ = 0;
                riseAnswer_ = 0;
                rise_.recoilPunished++;
            }
        }
        riseMine_ = mine;
        if (rg && !riseRg_ && a >= kFirstOwnMove && v[kRoundOver] == 0 &&
            fabsf(v[kDx]) * kPixels <= r.recoilNear) {
            rise_.recoils++;
            // (answered by the ones before this one)
            bool answer = std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < RecoilChance();
            recoilSeen_ += 1;
            recoilWatch_ = r.recoilSoon;
            if (answer) {
                riseAnswer_ = r.recoil;
                riseFirst_ = std::max(1, r.recoilPress - policy_->delay);
                riseClear_ = r.recoilClear && a >= 0xc8 && a <= 0xce && riseFirst_ >= 2 && RiseSteady()
                                 ? (a == 0xcc ? r.press2A : r.pressA) : -1;
                riseLet_ = 0;
                rise_.recoilAnswered++;
            }
        }
        riseRg_ = rg;
    }
    if (r.press > 0)
        PressWatch(v, a, down);
    if (riseDown_ && !down) {
        if (riseVeto_ && riseMet_ && r.hold > 0 && v[kRoundOver] == 0 && (a < 0x32 || a >= 0x96)) {
            riseHolding_ = r.hold; // (guarded through, and up unhit: on, while the attacker goes on)
            riseQuiet_ = 0;
        }
        riseVeto_ = false;
        if (v[kRoundOver] == 0) {
            riseSeen_ += 1;
            if ((int)nearbyintf(v[kOppAction]) >= kFirstOwnMove)
                riseOn_ += 1;
        }
    }
    riseDown_ = down;
}

// rise.py's Rise.act: while it sees itself down with the attacker on it, the rising's
// guard drawn once, and a rising guarded through held by sight in place of `action`.
int Player::RiseAct(int action)
{
    const Rise& r = policy_->rise;
    if (punishOn_ && !riseDown_) { // what follows its own recoil guard
        if (punishWait_ > 0) {
            punishWait_--;
            return RiseStands() ? r.stand : r.crouch;
        }
        int act = r.punish[punishStep_++];
        if (punishStep_ >= r.punish.size())
            punishOn_ = false;
        return act;
    }
    if (riseAnswer_ > 0 && !riseDown_) { // its answer to a recoil guard
        riseAnswer_--;
        rise_.recoilSteps++;
        if (riseFirst_ > 0) {
            riseFirst_--;
            if (riseClear_ >= 0 && riseAnswer_ == r.recoil - 2) { // the second step, once
                rise_.recoilCleared++;
                return riseClear_;
            }
            return r.idle;
        }
        return RiseStands() ? r.stand : r.crouch;
    }
    if (riseHolding_ > 0 && !riseDown_) { // its rising's guard going on, by sight
        rise_.held++;
        return RiseStands() ? r.stand : r.crouch;
    }
    if (pressLeft_ > 0 && !riseDown_) { // a held string's guard, by sight
        rise_.pressSteps++;
        return RiseStands() ? r.stand : r.crouch;
    }
    if (!riseDown_ || !riseMet_)
        return action;
    if (!riseDrawn_) {
        riseDrawn_ = true;
        rise_.met++;
        if (std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < RiseChance()) {
            riseVeto_ = true;
            rise_.guarded++;
        }
    }
    if (!riseVeto_)
        return action;
    rise_.steps++;
    if (RiseStands()) {
        rise_.stood++;
        return r.stand;
    }
    const int delay = policy_->delay;
    const float* v = seen_.data() + (size_t)(r.sight > 0 ? std::min(r.sight, delay) : delay) * kObsDim;
    if (v[kOppAir] > 0) // (under a flight taken to have landed: the crouching guard)
        return r.crouch;
    return action == r.stand || action == r.crouch ? action : r.crouch;
}

// rise.py's Rise.steady: its last recoilSteady inputs all hold one direction.
bool Player::RiseSteady() const
{
    size_t rows = std::min((size_t)policy_->rise.recoilSteady, inputs_.size() / kInputFeatures);
    for (size_t k = 1; k < rows; k++)
        if (inputs_[k * kInputFeatures] != inputs_[0] || inputs_[k * kInputFeatures + 1] != inputs_[1])
            return false;
    return true;
}

// rise.py's Rise.stands: the guard's height under the attacker as the guard sees it,
// `sight` steps late (the agent's delay unless the file says fewer): true, a standing
// guard (it is in the air and, with land, not down yet as it fell).
bool Player::RiseStands()
{
    const Rise& r = policy_->rise;
    const int delay = policy_->delay;
    const int s = r.sight > 0 ? std::min(r.sight, delay) : delay;
    const float* v = seen_.data() + (size_t)s * kObsDim;
    if (!(v[kOppAir] > 0))
        return HighSeen(v); // (on the ground: in a move only a standing guard stops)
    if (r.land) {
        float before = s < delay ? v[kObsDim + kOppVy] : riseOldVy_;
        if (StepsToLand(v[kOppY], v[kOppVy], before) < s) { // down by now, as it fell
            rise_.landed++;
            return false;
        }
    }
    return true;
}

int StepsToLand(float y, float vy, float vyBefore)
{
    double py = (double)y * 240, pv = (double)vy * 20, g = pv - (double)vyBefore * 20;
    if (!(g > 0.02 && g < 0.5))
        g = 0.09;
    int n = 0;
    while (py < 0 && n < 200) {
        py += 2.478 * pv + 2.037 * g;
        pv += g;
        n++;
    }
    return n;
}

void Player::SetMix(MixPlanner* mix, int side, double patienceMs)
{
    const Policy& p = *policy_;
    if (mix && ((p.mix.Empty() && p.press.Empty() && !p.air.on) || p.frameSkip != 1 || p.delay <= 0 ||
                p.history <= 0))
        mix = nullptr;
    mix_ = mix;
    side_ = side;
    if (!planner_)
        patienceMs_ = patienceMs;
    counts_.Clear();
    counted_ = false;
    Reset();
}

// At its opponent's knockdown (as the game is): its inputs for the `delay` frames until it
// sees it, its own play's from what it will see then, and the plan asked for from where
// they leave the fight.
void Player::OkiBegin(const float* view, bool deterministic)
{
    (void)view;
    const int delay = policy_->delay;
    std::vector<float> hist = inputs_, in(in_.size());
    uint8_t prev = prev_;
    std::vector<int> actions;
    // (oki_ready: a knockdown it saw coming, the hit of its own that made it `delay` frames
    // old or more: nothing of its own play before the plan. The planner then has the
    // `think` frames alone to work in, 150 ms of spare time where a plan takes the
    // tester's machine 100-160 ms: one not done is chosen from the options played by then,
    // OkiResult)
    const bool ready = policy_->mix.ready && planner_ && Hits(view) > 0 && hitAge_ >= delay;
    for (int k = 0; k < delay && !ready; k++) {
        std::copy(seen_.begin() + (size_t)(delay - k) * kObsDim,
                  seen_.begin() + (size_t)(delay - k + 1) * kObsDim, in.begin());
        std::copy(hist.begin(), hist.end(), in.begin() + kObsDim);
        int a = Sample(in.data(), deterministic);
        actions.push_back(a);
        Push(hist, prev, policy_->table[a]);
    }
    // (then the frames the planner works in, its own to fill: a crouching guard, or the way
    // in; the plan is for after them)
    const size_t own = actions.size();
    double shares[kAnswers];
    counts_.Belief(policy_->mix.prior, shares, policy_->mix.sight > 0);
    mix_->Begin(side_, actions, hist.data(), prev, deterministic, shares, nullptr, policy_->mix.think);
    actions.insert(actions.end(), mix_->prelude.begin(), mix_->prelude.end());
    Queue(actions, 0, own);
    okiPending_ = true;
    okiWanted_ = false;
    okiOn_ = false;
    oki_.asked++;
}

// The plans due on this frame (the inputs chosen when they were asked for are played).
void Player::MixResults(const float* view)
{
    if (okiPending_ && queue_.empty())
        OkiResult(view);
    if (pressPending_ && queue_.empty())
        PressResult(view);
    if (throwPending_ && queue_.empty())
        ThrowResult(view);
}

// The plans to ask for on this frame, as the game is: its opponent's knockdown, planned
// for once no other plan or route is on, while it is still down; a move of its own
// touching the opponent's guard (a contact: the guard starts, or starts again), planned
// from unless a plan or a combo's route is on.
void Player::MixBegins(const float* view, bool deterministic)
{
    const Policy& p = *policy_;
    int act = (int)nearbyintf(view[kOppAction]), frame = (int)nearbyintf(view[kOppFrame]);
    bool contact = IsGuard(act) && (!IsGuard(nowAct_) || act != nowAct_ || frame < nowFrame_);
    // Its opponent recovering in the air out of a hit reaction (src/efz.h: 0x9d, 0x9e
    // from 0x32-0x5f): wanted from the frame it begins, while it lasts.
    bool recovering = act == 0x9d || act == 0x9e;
    throwWanted_ = p.air.on && recovering &&
        (throwWanted_ || (nowAct_ >= 0x32 && nowAct_ < 0x60));
    nowAct_ = act;
    nowFrame_ = frame;
    bool down = IsDown(view);
    okiWanted_ = !p.mix.Empty() && down && (okiWanted_ || !wasDown_);
    wasDown_ = down;
    bool busy = pending_ || okiPending_ || pressPending_ || throwPending_ || routeOn_ ||
        !queue_.empty();
    if (okiWanted_ && !busy) {
        OkiBegin(view, deterministic);
        return;
    }
    if (throwWanted_ && !busy && !(in_[kSelfHitstun] > 0)) {
        ThrowBegin(view, deterministic);
        return;
    }
    if (contact && !busy && !p.press.Empty() && !(in_[kSelfHitstun] > 0))
        PressBegin(view, deterministic);
}

// On the frame its opponent's air recovery begins (airplan.py's live_throw): its inputs for
// the `delay` frames until it sees the recovery, its own play's from what it will see, and
// the catch asked for from where they leave the fight.
void Player::ThrowBegin(const float* view, bool deterministic)
{
    (void)view;
    const int delay = policy_->delay;
    okiOn_ = false;
    std::vector<float> hist = inputs_, in(in_.size());
    uint8_t prev = prev_;
    std::vector<int> actions;
    for (int k = 0; k < delay; k++) {
        std::copy(seen_.begin() + (size_t)(delay - k) * kObsDim,
                  seen_.begin() + (size_t)(delay - k + 1) * kObsDim, in.begin());
        std::copy(hist.begin(), hist.end(), in.begin() + kObsDim);
        int a = Sample(in.data(), deterministic);
        actions.push_back(a);
        Push(hist, prev, policy_->table[a]);
    }
    mix_->BeginThrow(side_, actions, inputs_.data(), prev_, deterministic, policy_->air.near);
    Queue(actions, 0, actions.size());
    throwPending_ = true;
    throwWanted_ = false;
    air_.asked++;
}

// `delay` frames after the recovery began, the throw, if there is one that catches and
// the game is where it was planned from.
void Player::ThrowResult(const float* view)
{
    typedef MixPlanner::Clock Clock;
    throwPending_ = false;
    Clock::time_point t0 = Clock::now();
    bool done = mix_->Done();
    if (!done) {
        Clock::time_point until = patienceMs_ < 0 ? Clock::time_point::max()
            : t0 + std::chrono::duration_cast<Clock::duration>(
                       std::chrono::duration<double, std::milli>(patienceMs_));
        done = mix_->Work(until);
    }
    double waited = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    air_.waitedMs += waited;
    air_.waitedMsMost = std::max(air_.waitedMsMost, waited);
    if (!done) {
        mix_->Cancel();
        air_.late++;
        return;
    }
    air_.planMs += mix_->ms;
    air_.planMsMost = std::max(air_.planMsMost, mix_->ms);
    air_.frames += mix_->frames;
    MixPlanner::Outcome outcome = mix_->outcome;
    mix_->outcome = MixPlanner::kNone;
    if (outcome != MixPlanner::kPlanned) {
        (outcome == MixPlanner::kNothing ? air_.nothing : air_.apart)++;
        return;
    }
    for (int i = 0; i < kObsDim; i++) {
        if (!(mix_->view[i] == view[i])) {
            air_.elsewhere++;
            return;
        }
    }
    air_.plans++;
    air_.played++;
    okiRoute_ = mix_->option;
    okiAt_ = 0;
    okiOn_ = !okiRoute_.empty();
}

// On the frame a move of its own touches the opponent's guard (pressplan.py's live plan):
// its inputs for the `delay` frames until it sees the guard (what is left of a planned
// move's own first, then its own play's from what it will see), and the plan asked for.
void Player::PressBegin(const float* view, bool deterministic)
{
    const int delay = policy_->delay;
    std::vector<int> rest;
    if (okiOn_) {
        rest.assign(okiRoute_.begin() + okiAt_, okiRoute_.end());
        okiOn_ = false;
    }
    std::vector<float> hist = inputs_, in(in_.size());
    uint8_t prev = prev_;
    std::vector<int> actions;
    for (int k = 0; k < delay; k++) {
        int a;
        if (k < (int)rest.size()) {
            a = rest[k];
        } else {
            std::copy(seen_.begin() + (size_t)(delay - k) * kObsDim,
                      seen_.begin() + (size_t)(delay - k + 1) * kObsDim, in.begin());
            std::copy(hist.begin(), hist.end(), in.begin() + kObsDim);
            a = Sample(in.data(), deterministic);
        }
        actions.push_back(a);
        Push(hist, prev, policy_->table[a]);
    }
    pressRest_.clear();
    if ((int)rest.size() > delay)
        pressRest_.assign(rest.begin() + delay, rest.end());
    double shares[kAnswers];
    counts_.PressBelief(policy_->press.prior, shares, policy_->press.sight > 0);
    int theirs = (int)nearbyintf(view[kOppAction]);
    bool crouching = (theirs >= 0x99 && theirs <= 0x9b) || theirs == 0xa9;
    // (its history as it is now: the planner pushes each input as it plays it)
    mix_->BeginPress(side_, actions, inputs_.data(), prev_, deterministic, shares,
                     crouching ? 0x06 : 0x02);
    Queue(actions, rest.size(), actions.size());
    pressPending_ = true;
    press_.asked++;
}

// `delay` frames after the contact, the plan, if the game is where it was planned from;
// nothing planned: on with what was left of the planned move it was playing.
void Player::PressResult(const float* view)
{
    typedef MixPlanner::Clock Clock;
    pressPending_ = false;
    std::vector<int> rest;
    rest.swap(pressRest_);
    auto on = [&](const std::vector<int>& actions) {
        okiRoute_ = actions;
        okiAt_ = 0;
        okiOn_ = !actions.empty();
    };
    Clock::time_point t0 = Clock::now();
    bool done = mix_->Done();
    if (!done) {
        Clock::time_point until = patienceMs_ < 0 ? Clock::time_point::max()
            : t0 + std::chrono::duration_cast<Clock::duration>(
                       std::chrono::duration<double, std::milli>(patienceMs_));
        done = mix_->Work(until);
    }
    double waited = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    press_.waitedMs += waited;
    press_.waitedMsMost = std::max(press_.waitedMsMost, waited);
    if (!done) {
        mix_->Cancel();
        press_.late++;
        on(rest);
        return;
    }
    press_.planMs += mix_->ms;
    press_.planMsMost = std::max(press_.planMsMost, mix_->ms);
    press_.frames += mix_->frames;
    MixPlanner::Outcome outcome = mix_->outcome;
    mix_->outcome = MixPlanner::kNone;
    if (outcome != MixPlanner::kPlanned) {
        (outcome == MixPlanner::kNothing ? press_.nothing : press_.apart)++;
        on(rest);
        return;
    }
    for (int i = 0; i < kObsDim; i++) {
        if (!(mix_->view[i] == view[i])) {
            press_.elsewhere++;
            return;
        }
    }
    press_.plans++;
    int kinds = (int)policy_->press.kinds.size(), k = mix_->kinds[mix_->chosen];
    press_.drawn.resize((size_t)kinds + 2, 0);
    size_t slot = k == MixPlanner::kWait ? (size_t)kinds : k == MixPlanner::kOwnPlay
        ? (size_t)kinds + 1 : (size_t)std::min(std::max(k, 0), kinds - 1);
    press_.drawn[slot]++;
    if (k != MixPlanner::kOwnPlay)
        press_.played++;
    on(mix_->option);
}

// `delay` frames after the knockdown, the plan, if the game is where it was planned from.
void Player::OkiResult(const float* view)
{
    typedef MixPlanner::Clock Clock;
    okiPending_ = false;
    Clock::time_point t0 = Clock::now();
    bool done = mix_->Done();
    // (okiplan:4: a plan not done is drawn from the options played by now, at once: the
    // game waits only for one that has none yet)
    if (!done && mix_->Settle()) {
        oki_.settled++;
        done = true;
    }
    if (!done) {
        Clock::time_point until = patienceMs_ < 0 ? Clock::time_point::max()
            : t0 + std::chrono::duration_cast<Clock::duration>(
                       std::chrono::duration<double, std::milli>(patienceMs_));
        done = mix_->Work(until);
        if (!done && mix_->Settle()) {
            oki_.settled++;
            done = true;
        }
    }
    double waited = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    oki_.waitedMs += waited;
    oki_.waitedMsMost = std::max(oki_.waitedMsMost, waited);
    if (!done) {
        mix_->Cancel();
        oki_.late++;
        return;
    }
    oki_.planMs += mix_->ms;
    oki_.planMsMost = std::max(oki_.planMsMost, mix_->ms);
    oki_.frames += mix_->frames;
    MixPlanner::Outcome outcome = mix_->outcome;
    mix_->outcome = MixPlanner::kNone;
    if (outcome != MixPlanner::kPlanned) {
        (outcome == MixPlanner::kNothing ? oki_.nothing : oki_.apart)++;
        return;
    }
    for (int i = 0; i < kObsDim; i++) {
        if (!(mix_->view[i] == view[i])) {
            oki_.elsewhere++;
            return;
        }
    }
    oki_.plans++;
    // (by kind: the library's, then the wait and its own play)
    int kinds = (int)policy_->mix.kinds.size(), k = mix_->kinds[mix_->chosen];
    oki_.drawn.resize((size_t)kinds + 2, 0);
    size_t slot = k == MixPlanner::kWait ? (size_t)kinds : k == MixPlanner::kOwnPlay
        ? (size_t)kinds + 1 : (size_t)std::min(std::max(k, 0), kinds - 1);
    oki_.drawn[slot]++;
    if (!mix_->option.empty()) {
        oki_.played++;
        okiRoute_ = mix_->option;
        okiAt_ = 0;
        okiOn_ = true;
    }
}

void Player::SetCpuPlanner(Planner* planner, int side, int level, bool realtime)
{
    planner->SetCpuLevel(level);
    // At level four only spend spare frame time. On the due frame use
    // completed options immediately, even if the wider search is unfinished.
    const double wait = !realtime ? -1 : level == 4 ? 0 : 8;
    SetPlanner(planner, side, wait, wait);
}

void Player::SetPlanner(Planner* planner, int side, double patienceMs, double againMs)
{
    const Policy& p = *policy_;
    if (planner && (p.routes.Empty() || p.frameSkip != 1 || p.delay <= 0 || p.history <= 0))
        planner = nullptr;
    planner_ = planner;
    side_ = side;
    patienceMs_ = patienceMs;
    againMs_ = patienceMs < 0 ? patienceMs : againMs;
    Reset();
}

void Player::PushInput(uint8_t c)
{
    Push(inputs_, prev_, c);
}

void Player::Played(uint8_t controls)
{
    if (!pushed_)
        return;
    pushed_ = false;
    inputs_ = inputsBefore_;
    prev_ = prevBefore_;
    Push(inputs_, prev_, controls);
}

int Player::Sample(const float* in, bool deterministic)
{
    policy_->LogProbs(in, probs_.data());
    int n = policy_->Actions();
    if (deterministic)
        return (int)(std::max_element(probs_.begin(), probs_.end()) - probs_.begin());
    double u = std::uniform_real_distribution<double>(0.0, 1.0)(rng_), sum = 0;
    for (int a = 0; a < n; a++) {
        sum += exp((double)probs_[a]);
        if (u < sum)
            return a;
    }
    return n - 1;
}

// LiveRoutes._begin: at its hit (or hitAge_ frames after: a plan was awaited), its inputs
// for the `delay` frames until it sees the hit, chosen now: the route's it is on, then
// its own play's from what it will see then (the views it has); and the plan asked for,
// the rest of that route after them one of the options.
void Player::Begin(const float* view, bool deterministic)
{
    const int delay = policy_->delay;
    // (the route begins `lead` steps after the hit: its delay, or the file's route_confirm)
    const int lead = policy_->routes.confirm > 0 ? std::min(policy_->routes.confirm, delay) : delay;
    std::vector<int> rest;
    if (routeOn_) {
        rest.assign(route_.begin() + routeAt_, route_.end());
    } else if (okiOn_) { // its okizeme hit: what is left of it, as a route it is on
        rest.assign(okiRoute_.begin() + okiAt_, okiRoute_.end());
        okiOn_ = false;
    }
    std::vector<float> hist = inputs_, in(in_.size());
    uint8_t prev = prev_;
    std::vector<int> actions;
    for (int k = 0; k < lead; k++) {
        int a;
        if (k < (int)rest.size()) {
            a = rest[k];
        } else {
            std::copy(seen_.begin() + (size_t)(delay - k) * kObsDim,
                      seen_.begin() + (size_t)(delay - k + 1) * kObsDim, in.begin());
            std::copy(hist.begin(), hist.end(), in.begin() + kObsDim);
            a = Sample(in.data(), deterministic);
        }
        actions.push_back(a);
        Push(hist, prev, policy_->table[a]);
    }
    stats_.again += planned_;
    pendingFirst_ = !planned_;
    waitMs_ = planned_ ? againMs_ : patienceMs_;
    // The CPU may queue fewer frames than the model's observation delay.
    // Resume exactly where those inputs end if no new plan arrives.
    kept_.clear();
    if ((int)rest.size() > lead)
        kept_.assign(rest.begin() + lead, rest.end());
    planner_->Begin(side_, hitMove_, actions, hist.data(), prev, deterministic, view, hitAge_,
                    kept_, planned_);
    pendingMove_ = hitMove_;
    pendingOffset_ = lead + hitAge_;
    Queue(actions, rest.size(), actions.size());
    pending_ = true;
    routeOn_ = false;
    planned_ = true;
    plannedMove_ = hitMove_;
}

// LiveRoutes._result: `delay` frames after its hit, the plan, if the game is where it was
// planned from and the combo goes on. Until a plan says otherwise, on with the route it
// was on; a combo's first plan late: the chooser's pick.
void Player::Result(const float* view)
{
    typedef Planner::Clock Clock;
    pending_ = false;
    Clock::time_point t0 = Clock::now();
    bool done = planner_->Done();
    if (!done && waitMs_ != 0) {
        Clock::time_point until = waitMs_ < 0 ? Clock::time_point::max()
            : t0 + std::chrono::duration_cast<Clock::duration>(
                       std::chrono::duration<double, std::milli>(waitMs_));
        done = planner_->Work(until);
    }
    int hits = Hits(view);
    if (hits > 0 && !kept_.empty()) {
        route_.swap(kept_);
        routeAt_ = 0;
        routeOn_ = true;
    }
    kept_.clear();
    if (!done && settle_ && planner_->Settle()) {
        stats_.settled++;
        done = true;
    }
    double waited = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    stats_.waitedMs += waited;
    stats_.waitedMsMost = std::max(stats_.waitedMsMost, waited);
    if (!done) {
        planner_->Cancel();
        stats_.late++;
        // (the chooser sees what the agent sees now: its hit)
        if (pendingFirst_ && hits > 0 && !policy_->chooser.Empty()) {
            int r = policy_->Choose(in_.data(), pendingMove_, pendingOffset_, &values_);
            if (r >= 0) {
                const Routes& routes = policy_->routes;
                const Routes::Route& rt = routes.list[r];
                route_.assign(routes.actions.begin() + rt.begin + pendingOffset_,
                              routes.actions.begin() + rt.begin + rt.size);
                routeAt_ = 0;
                routeOn_ = true;
                stats_.chooser++;
            }
        }
        return;
    }
    stats_.planMs += planner_->ms;
    stats_.planMsMost = std::max(stats_.planMsMost, planner_->ms);
    Planner::Outcome outcome = planner_->outcome;
    planner_->outcome = Planner::kNone;
    if (outcome == Planner::kOwn) {
        stats_.own++;
        return;
    }
    if (outcome != Planner::kPlanned) {
        stats_.apart++;
        return;
    }
    if (hits == 0) {
        stats_.over++;
        return;
    }
    for (int i = 0; i < kObsDim; i++) {
        if (!(planner_->expected[i] == view[i])) {
            stats_.elsewhere++;
            return;
        }
    }
    stats_.plans++;
    if (planner_->chosen >= 0) {
        stats_.routes++;
        route_ = planner_->route;
        routeAt_ = 0;
        routeOn_ = true;
    } else {
        routeOn_ = false;
    }
}

void Player::Observe(const float* view)
{
    // Played can replace the policy's suggestion with the actual input,
    // including frames the human controlled from the start.
    inputsBefore_ = inputs_;
    prevBefore_ = prev_;
    pushed_ = true;
    // efz_env.history.Delay.push: the view of `delay` decisions before (a match's first
    // view fills the past).
    const int delay = policy_->delay;
    if (fresh_) {
        for (int k = 0; k <= delay; k++)
            std::copy(view, view + kObsDim, seen_.begin() + (size_t)k * kObsDim);
        riseOldVy_ = view[kOppVy];
        fresh_ = false;
    } else {
        riseOldVy_ = seen_[(size_t)delay * kObsDim + kOppVy];
        std::copy_backward(seen_.begin(), seen_.end() - kObsDim, seen_.end());
        std::copy(view, view + kObsDim, seen_.begin());
    }
}

uint8_t ComboAssist::Step(Player& player, const float* view, bool hitReaction)
{
    if (!hitReaction)
        cancelled_ = false;
    // Never take over a trade, a block or the victim's wake-up.
    if (hitReaction && view[kSelfHitstun] > 0)
        cancelled_ = true;
    bool take = hitReaction && Hits(view) > 0 && !cancelled_;
    if (active_ && !take)
        player.StopCombo();
    starts += take && !active_;
    active_ = take;
    if (take)
        return player.Step(view, true);

    // Track the human's views and controls without sampling a move or
    // starting a speculative plan. Played supplies the actual byte next frame.
    player.Observe(view);
    return 0;
}

uint8_t ComboAssist::Input(Player& player, uint8_t manual, uint8_t combo)
{
    // The player can hold or release the starter. A fresh press, including
    // a direction, wins immediately and locks us out for this hit reaction.
    bool pressed = (manual & ~previous_) != 0;
    previous_ = manual;
    if (active_ && pressed) {
        active_ = false;
        cancelled_ = true;
        ++interrupts;
        player.StopCombo();
    }
    return active_ ? combo : manual;
}

uint8_t Player::Step(const float* view, bool actionable, bool deterministic)
{
    pushed_ = false;
    if (held_ > 0) {
        held_--;
        return bytes_;
    }
    if (!actionable)
        return 0;
    Observe(view);
    const int delay = policy_->delay;
    std::copy(seen_.begin() + (size_t)delay * kObsDim, seen_.begin() + (size_t)(delay + 1) * kObsDim,
              in_.begin());
    std::copy(inputs_.begin(), inputs_.end(), in_.begin() + kObsDim);
    if (mix_) { // what it sees of its opponent, counted
        counts_.Update(in_.data(), policy_->mix.Empty() ? policy_->press.invincible
                                                         : policy_->mix.invincible);
        counted_ = true;
    }
    if (policy_->rise.on)
        RiseWatch();
    if (policy_->risk.on)
        RiskWatch();
    if (policy_->react.on) {
        if (policy_->react.recover)
            ReactRound();
        ReactWatch();
    }
    int action;
    bool own = false; // the step is its own play's
    if (!planner_ && !mix_) {
        action = Sample(in_.data(), deterministic);
        own = true;
    } else if (!planner_) {
        // Its okizeme and pressure planned, its combos its own.
        MixResults(view);
        MixBegins(view, deterministic);
        if (okiOn_ && (okiAt_ >= okiRoute_.size() || in_[kSelfHitstun] > 0))
            okiOn_ = false;
        if (!queue_.empty()) {
            action = queue_.front();
            queue_.pop_front();
            own = policy_->risk.ahead && queueOwn_.front();
            queueOwn_.pop_front();
        } else if (okiOn_) {
            action = okiRoute_[okiAt_++];
        } else {
            action = Sample(in_.data(), deterministic);
            own = true;
        }
    } else {
        // LiveRoutes.__call__: the inputs chosen at its hit, then the route chosen (until
        // its actions run out or the combo is over), else its own play; a hit of its own
        // (its combo counter, as the game is) starts a plan: the combo's first, and with
        // replan each new move's.
        int hits = Hits(view);
        if (hits > prevHits_) {
            hitMove_ = (int)nearbyintf(view[kSelfAction]);
            hitAge_ = 0;
        } else {
            hitAge_++;
        }
        if (hits == 0)
            planned_ = false;
        if (pending_ && queue_.empty())
            Result(view);
        if (mix_)
            MixResults(view);
        if (routeOn_ && ((hits == 0 && routeAt_ > 0) || routeAt_ >= route_.size()))
            routeOn_ = false; // it ended, or dropped
        bool again = policy_->routes.replan ? !(planned_ && hitMove_ == plannedMove_)
                                            : prevHits_ == 0 && !routeOn_;
        // (a plan of the one kind while the other's inputs are being played waits)
        if (!pending_ && !okiPending_ && !pressPending_ && !throwPending_ && hits > 0 && again)
            Begin(view, deterministic);
        if (mix_) {
            MixBegins(view, deterministic);
            // What it planned: until its inputs end, it sees itself hit, or a route is on.
            if (okiOn_ && (okiAt_ >= okiRoute_.size() || in_[kSelfHitstun] > 0 || routeOn_))
                okiOn_ = false;
        }
        if (!queue_.empty()) {
            action = queue_.front();
            queue_.pop_front();
            own = policy_->risk.ahead && queueOwn_.front();
            queueOwn_.pop_front();
        } else if (routeOn_) {
            action = route_[routeAt_++];
        } else if (okiOn_) {
            action = okiRoute_[okiAt_++];
        } else {
            action = Sample(in_.data(), deterministic);
            own = true;
        }
        prevHits_ = hits;
    }
    if (policy_->rise.on) {
        int guarded = RiseAct(action);
        if (guarded != action)
            own = false; // (its guard on rising: not a press)
        action = guarded;
    }
    if (policy_->risk.on && own)
        action = RiskAct(view, action);
    if (policy_->react.on)
        action = ReactAct(action, own);
    if (policy_->approach.on)
        action = ApproachAct(view, action, own);
    last_ = action;
    bytes_ = policy_->table[action];
    PushInput(bytes_);
    held_ = policy_->frameSkip - 1;
    return bytes_;
}

} // namespace agent
} // namespace efz
