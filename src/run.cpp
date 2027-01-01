// FNaF3 Vita port - runtime core: frames, objects, selection, expressions, animation
#include "run.hpp"
#include <set>
extern bool gWorld;
#include <cstdarg>

Run* gRun = nullptr;

// ------------------------------------------------------------ value helpers
std::string lower(const std::string& s) { std::string r = s; for (auto& c : r) c = (char)tolower((unsigned char)c); return r; }
std::string fmt_double(double d) {
    char b[64];
    if (d == (double)(long long)d && fabs(d) < 1e15) { snprintf(b, sizeof b, "%.1f", d); }
    else snprintf(b, sizeof b, "%.10g", d);
    return b;
}
bool compareValues(const Value& a, const Value& b, int cmp) {
    if (a.t == Value::STR || b.t == Value::STR) {
        int c = a.getString().compare(b.getString());
        return compareInts(c < 0 ? -1 : (c > 0 ? 1 : 0), 0, cmp);
    }
    if (a.t == Value::INT && b.t == Value::INT) return compareInts(a.i, b.i, cmp);
    double x = a.getDouble(), y = b.getDouble();
    switch (cmp) {
        case 0: return x == y; case 1: return x != y; case 2: return x <= y;
        case 3: return x < y; case 4: return x >= y; case 5: return x > y;
    }
    return false;
}
static Value vAdd(const Value& a, const Value& b) {
    if (a.t == Value::STR || b.t == Value::STR) return Value(a.getString() + b.getString());
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i + b.i);
    return Value(a.getDouble() + b.getDouble());
}
static Value vSub(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i - b.i);
    return Value(a.getDouble() - b.getDouble());
}
static Value vMul(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(a.i * b.i);
    return Value(a.getDouble() * b.getDouble());
}
static Value vDiv(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(b.i == 0 ? 0 : a.i / b.i);
    double d = b.getDouble();
    return Value(d == 0 ? 0.0 : a.getDouble() / d);
}
static Value vMod(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value(b.i == 0 ? 0 : a.i % b.i);
    double d = b.getDouble();
    return Value(d == 0 ? 0.0 : fmod(a.getDouble(), d));
}
static Value vPow(const Value& a, const Value& b) {
    if (a.t == Value::INT && b.t == Value::INT) return Value((int)pow((double)a.i, (double)b.i));
    return Value(pow(a.getDouble(), b.getDouble()));
}

Value vAddPub(const Value& a, const Value& b) { return vAdd(a, b); }
Value vSubPub(const Value& a, const Value& b) { return vSub(a, b); }

// ------------------------------------------------------------ objects
void Obj::setImage(int h) {
    img = h;
    const ImgInfo* ii = gfx::info(h);
    if (ii) { imgW = ii->w; imgH = ii->h; hotX = ii->hx; hotY = ii->hy; }
}

bool Run::init(App* a) {
    app = a;
    gvals = app->globalValuesInit;
    gstrs = app->globalStringsInit;
    gRun = this;
    rndSeed = ENVC("FNAF_SEED") ? (uint32_t)atoi(ENVC("FNAF_SEED")) : (uint32_t)now_ms();
    return true;
}

int Run::random(int n) {
    rndSeed = rndSeed * 214013u + 2531011u;
    uint32_t r = (rndSeed >> 16) & 0x7FFF;
    if (n <= 0) return 0;
    return (int)((r * (uint32_t)n) / 32768u);
}

OIL* Run::getOil(short oi) {
    if (oi >= 0 && oi < (short)oilFast.size() && oilFast[oi]) return oilFast[oi];
    auto it = oils.find(oi);
    if (it != oils.end()) { if (oi >= 0) { if (oi >= (short)oilFast.size()) oilFast.resize(oi + 1, nullptr); oilFast[oi] = it->second; } return it->second; }
    OIDef* d = app->oi(oi);
    if (!d) return nullptr;
    OIL* l = new OIL(); l->oi = oi; l->def = d; l->self.push_back(l);
    oils[oi] = l; oilList.push_back(l);
    if (oi >= 0) { if (oi >= (short)oilFast.size()) oilFast.resize(oi + 1, nullptr); oilFast[oi] = l; }
    return l;
}

const std::vector<short>& Run::named(const std::string& name) {
    static std::unordered_map<std::string, std::vector<short>> cache;
    auto it = cache.find(name); if (it != cache.end()) return it->second;
    auto& v = cache[name]; for (auto& kv : app->ois) if (kv.second->name == name) v.push_back(kv.first);
    return v;
}
const std::vector<OIL*>& Run::oilsOf(short oi) {
    static const std::vector<OIL*> none;
    if (oi >= 0) { OIL* l = getOil(oi); return l ? l->self : none; }
    auto it = qualOils.find(oi);
    if (it != qualOils.end()) return it->second;
    std::vector<OIL*>& out = qualOils[oi];
    int q = oi & 0x7FFF;
    for (auto& kv : app->ois) {
        OIDef* d = kv.second;
        if (d->type < 2) continue;
        for (int i = 0; i < 8; i++) if (d->quals[i] == q) { OIL* l = getOil(d->handle); if (l) out.push_back(l); break; }
    }
    return out;
}

Obj* Run::createObject(short oi, int x, int y, int layer, short hfii) {
    OIDef* d = app->oi(oi);
    if (!d || d->type < 2) return nullptr;
    if (ENVC("FNAF_CREATELOG")) LOG("t=%d create %s at %d,%d L%d\n", (int)timer, d->name.c_str(), x, y, layer);
    Obj* o = new Obj();
    o->number = nextNumber++;
    o->oi = oi; o->type = d->type; o->def = d;
    o->oil = getOil(oi);
    o->x = x; o->y = y;
    o->layer = std::max(0, std::min(layer, (int)fr->layers.size() - 1));
    o->z = ++zCounter;
    o->visible = (d->flags2 & 8) != 0;
    o->createdLoop = loopCount;
    o->ink = d->ink; o->inkParam = d->inkParam;
    int eff = d->ink & 0xFFFF;
    if ((d->ink & 0xFF) == 1 && !(d->ink & 0x1000)) o->blend = std::min(255, std::max(0, d->inkParam * 2));
    if (d->ink & 0x1000) o->blend = 255 - (((uint32_t)d->inkParam >> 24) & 0xFF);
    (void)eff;
    for (int v : d->values) o->values.push_back(Value(v));
    o->strings = d->strings;
    if (d->flags2 & 128) o->flags = (uint32_t)d->vflags;
    switch (d->type) {
        case 2:
            if (d->anims && d->anims->nAnim > 0) {
                o->hasAnim = true;
                o->rcAnim = 0; o->rcSpeed = 0;
                if (!d->moves.empty()) {
                    o->mv = &d->moves[0]; o->mvType = o->mv->type;
                    {   // direction at start is a mask of allowed directions: pick one at random
                        unsigned m = (unsigned)o->mv->dirAtStart; std::vector<int> ds;
                        for (int k = 0; k < 32; k++) if ((m >> k) & 1) ds.push_back(k);
                        o->rcDir = ds.empty() ? 0 : ds[random((int)ds.size())];
                    }
                    if (o->mv->type == 4) {   // bouncing ball
                        o->ballSpeed = o->mv->mbSpeed << 8; o->rcSpeed = o->mv->mbSpeed;
                        o->mvStopped = !o->mv->moveAtStart;
                        if (o->mvStopped) { o->ballStop = o->rcSpeed | 0x8000; o->rcSpeed = 0; o->ballSpeed = 0; }
                    }
                    if (o->mv->type == 5 && !o->mv->steps.empty()) {
                        o->mtXS = x; o->mtYS = y; o->mvStopped = false;
                        pathGo(o, 0);
                        if (!o->mv->moveAtStart) pathStop(o);
                    }
                }
                updateAnim(o, false);
            }
            break;
        case 3: {
            if (!d->texts.empty()) {
                o->text = d->texts[0].text; o->textColor = d->texts[0].color; o->textFont = d->texts[0].font; o->textFlags = d->texts[0].flags;
            }
            o->boxW = d->tcx; o->boxH = d->tcy;
            break;
        }
        case 7: {
            o->cval = Value(d->ctInit); o->cmin = d->ctMin; o->cmax = d->ctMax;
            o->boxW = d->ccx; o->boxH = d->ccy; o->textFont = d->font; o->textColor = d->cColor1;
            break;
        }
        default: break;
    }
    if (gWorld && d->type != 2 && !d->moves.empty()) {   // FNaF World gives counters (damage numbers) and texts movements too
        o->mv = &d->moves[0]; o->mvType = o->mv->type;
        unsigned m = (unsigned)o->mv->dirAtStart; std::vector<int> ds;
        for (int k = 0; k < 32; k++) if ((m >> k) & 1) ds.push_back(k);
        o->rcDir = ds.empty() ? 0 : ds[random((int)ds.size())];
        if (o->mv->type == 4) {
            o->ballSpeed = o->mv->mbSpeed << 8; o->rcSpeed = o->mv->mbSpeed;
            o->mvStopped = !o->mv->moveAtStart;
            if (o->mvStopped) { o->ballStop = o->rcSpeed | 0x8000; o->rcSpeed = 0; o->ballSpeed = 0; }
        }
        if (o->mv->type == 5 && !o->mv->steps.empty()) {
            o->mtXS = x; o->mtYS = y; o->mvStopped = false;
            pathGo(o, 0);
            if (!o->mv->moveAtStart) pathStop(o);
        }
    }
    if (d->flags & 4) {   // global object: restore values from previous frame
        auto it = globals.find(oi);
        if (it != globals.end()) {
            size_t& k = globalsUsed[oi];
            if (k < it->second.size()) {
                GlobSave& g = it->second[k++];
                o->values = g.values; o->strings = g.strings; o->flags = g.flags;
                if (d->type == 7) o->cval = g.cval;
                if (d->type == 3) o->text = g.text;
            }
        }
    }
    objects.push_back(o);
    o->oil->objs.push_back(o);
    if (d->type >= 32) {
        o->ext = create_extension(this, o);
        if (o->ext) { o->ext->ho = o; extObjs.push_back(o); o->ext->create(this); }
    }
    return o;
}

void Run::destroyObject(Obj* o) {
    if (ENVC("FNAF_CREATELOG")) LOG("t=%d destroy %s grp %d\n", (int)timer, o->def->name.c_str(), curGroupIndex);
    if (o->dead) return;
    o->dead = true;
    destroyQueue.push_back(o);
}

int Run::offX(const Obj* o) const { return gWorld && (o->def->oeFlags & 2048) ? winX : 0; }
int Run::offY(const Obj* o) const { return gWorld && (o->def->oeFlags & 2048) ? winY : 0; }
void Run::flushDestroyed() {
    for (size_t k = 0; k < ghosts.size();) if (ghostT(ghosts[k]) >= ghosts[k]->def->fadeOutMs) { delete ghosts[k]; ghosts.erase(ghosts.begin() + k); } else k++;
    if (destroyQueue.empty()) return;
    for (Obj* o : destroyQueue) {
        if (o->ext) { o->ext->destroy(this); delete o->ext; o->ext = nullptr; extObjs.erase(std::remove(extObjs.begin(), extObjs.end(), o), extObjs.end()); }
        auto& v = o->oil->objs; v.erase(std::remove(v.begin(), v.end(), o), v.end());
        auto& s = o->oil->sel; s.erase(std::remove(s.begin(), s.end(), o), s.end());
        objects.erase(std::remove(objects.begin(), objects.end(), o), objects.end());
        for (auto& kv : forEachLists) { auto& f = kv.second; f.erase(std::remove(f.begin(), f.end(), o), f.end()); }
        for (auto& kv : forEachCur) if (kv.second == o) kv.second = nullptr;
        if (gWorld && o->def->fadeOutMs && o->visible && o->shown && o->img >= 0 && ghosts.size() < 32) {   // it fades away instead of vanishing
            Obj* g = new Obj(*o); g->ext = nullptr; g->mv = nullptr; g->oil = nullptr; g->hasAnim = false; g->dead = false; g->ghostAt = timer; ghosts.push_back(g);
        }
        if (trigObj == o) trigObj = nullptr;
        if (trig2ndObj == o) trig2ndObj = nullptr;
        delete o;
    }
    destroyQueue.clear();
}

void Run::resortZ() {}

Value* Run::objValue(Obj* o, int idx) {
    if (idx < 0 || idx > 255) return nullptr;
    if ((int)o->values.size() <= idx) o->values.resize(idx + 1, Value(0));
    return &o->values[idx];
}
std::string* Run::objString(Obj* o, int idx) {
    if (idx < 0 || idx > 255) return nullptr;
    if ((int)o->strings.size() <= idx) o->strings.resize(idx + 1);
    return &o->strings[idx];
}
void Run::setCounter(Obj* o, const Value& v) {
    Value nv = v;
    if (o->cmin < o->cmax || o->cmin != 0 || o->cmax != 0) {
        double d = nv.getDouble();
        if (d < o->cmin) nv = Value(o->cmin);
        else if (d > o->cmax) nv = Value(o->cmax);
    }
    o->cval = nv;
}

// ------------------------------------------------------------ frames
bool isExtTrigger(int type, int num) {
    if (type == 42) return num == 0 || num == 1 || num == 2 || num == 3 || num == 4 || num == 6 || num == 8 || num == 10;
    if (type == 44) return num == 0 || num == 1 || num == 2;
    return false;
}
static bool isTriggerCode(int code) {
    switch (code) {
        case (int)0xFFFAFFFC:   // ONEVENT (-6,-4)
            return true;
    }
    return false;
}

#ifndef CODE
#define CODE(lo, hi) ((int)(((uint32_t)(uint16_t)(short)(hi) << 16) | (uint16_t)(short)(lo)))
#endif
// Small corrections of the game's own events.
//   map: tents and doors open after a moment of walking into them, not after one or two seconds
//   battles: bytes stop attacking once the fight is won; "Victory!" waits for the last attack
//   clock ending: with the PC's pictures its joke plant and sounds go
static void portFixes(App* app, int index, std::vector<Group>& G) {
    auto is = [&](const Evt& c, const char* name) { OIDef* d = c.type() > 0 ? app->oi(c.oi) : nullptr; return d && d->name == name; };
    auto need = [&](Group& g, int num) { Evt e; e.code = CODE(-1, num); e.oi = -1; g.c.insert(g.c.begin(), e); };
    if (index == 5) for (auto& g : G) {
        bool byte = false, battle = false, none = false, stage1 = false;
        for (auto& c : g.c) {
            int v;
            for (const char* n : {"enter tent", "enter tent 2", "in"})
                if (is(c, n) && c.p.size() == 2 && Run::constant(c.p[1], v) && c.p[1].exp.cmp == 5 && v >= 25 && !c.p[1].exp.toks.empty()) { c.p[1].exp.toks[0].iv = 6; c.p[1].exp.toks[0].dv = 6; }
            if (is(c, "Byte Icon")) byte = true;
            if (is(c, "battle") && c.p.size() == 1 && Run::constant(c.p[0], v) && v == 0 && c.p[0].exp.cmp == 5) battle = true;
            if (is(c, "target") && c.p.size() == 1 && Run::constant(c.p[0], v) && v == 0 && c.p[0].exp.cmp == 0) none = true;
            if (is(c, "victory stage") && c.p.size() == 1 && Run::constant(c.p[0], v) && v == 1 && c.p[0].exp.cmp == 0) stage1 = true;
        }
        if (byte && battle) need(g, -900);
        if (none && stage1) need(g, -901);
    }
    extern bool pcClockEnding();
    if (index == 28 && pcClockEnding()) for (auto& g : G)
        for (size_t k = 0; k < g.a.size();) {
            const Evt& a = g.a[k];
            const bool drop = is(a, "Active 3") || ((a.code == CODE(-2, 11) || a.code == CODE(-2, 12)) && !a.p.empty() && (a.p[0].s1 == 40 || a.p[0].s1 == 114));
            if (drop) g.a.erase(g.a.begin() + k); else k++;
        }
}

// Music, voice lines and effects that the Android version replaced with another sound or dropped (it is the smaller
// download): the maps of the glitched worlds, the boss theme, four lines of Foxy Fighters, the guns of In Space...
// The events get numbers that play the PC sound when PC MUSIC is on and the PC files are installed.
static void addOiImages(App* app, short oi, std::set<int>& imgs);
static void pcSounds(App* app, int index, std::vector<Group>& G) {
    auto cond = [&](const Group& g, const char* name, int value, int cmp) {
        for (auto& c : g.c) { int v; OIDef* d = c.type() == 7 ? app->oi(c.oi) : nullptr;
            if (d && d->name == name && c.p.size() == 1 && Run::constant(c.p[0], v) && v == value && c.p[0].exp.cmp == cmp) return true; }
        return false;
    };
    int n = 0;
    auto swap = [&](Group& g, int from, int to) {
        for (auto& a : g.a) if ((a.code == CODE(-2, 11) || a.code == CODE(-2, 12)) && !a.p.empty() && a.p[0].s1 == from) { a.p[0].s1 = (short)snd::swapSound(from, to); n++; }
        for (auto& c : g.c) if (c.code == CODE(-2, -1) && !c.p.empty() && !c.p[0].hasExp && c.p[0].s1 == from) c.p[0].s1 = (short)snd::swapSound(from, to);
    };
    auto add = [&](Group& g, int sound, int channel) {
        Evt e; e.code = CODE(-2, 900); e.oi = -1; e.np = 1; e.p.resize(1); e.p[0].s1 = (short)snd::swapSound(-1, sound); e.p[0].s2 = (short)(channel - 1); g.a.push_back(e); n++;
    };
    for (auto& g : G) {
        if (index == 5) {
            if (cond(g, "area", 14, 0) || cond(g, "area", 17, 0)) swap(g, 108, 110);
            else if (cond(g, "area", 20, 0)) swap(g, 93, 113);
            else if (cond(g, "area", 23, 0)) swap(g, 0, 115);
            else if (cond(g, "area", 50, 0)) swap(g, 108, 275);
            else if (cond(g, "boss", 0, 5)) swap(g, 112, 117);
            else if (cond(g, "what attack effect", 1, 0)) swap(g, 82, 95);
        } else if (index == 10) swap(g, 120, 319);   // PC sound 123; that number is a short blip on Android
        else if (index == 11) swap(g, 120, 124);
        else if (index == 34) swap(g, 31, 175);
        else if (index == 32) {
            static const int line[][2] = {{5, 204}, {7, 206}, {32, 211}, {50, 212}};
            for (auto& l : line) if (cond(g, "comm", l[0], 0)) swap(g, 123, l[1]);
        } else if (index == 31) {
            static const int s[][2] = {{160, 3}, {162, 4}, {163, 5}, {164, 5}, {165, 6}, {166, 7}};
            for (int k = 0; k < 6; k++) if (cond(g, "play", k + 1, 0)) add(g, s[k][0], s[k][1]);
        } else if (index == 35) {
            bool timer = false; for (auto& c : g.c) if (c.code == CODE(-4, -8)) timer = true;
            if (timer) for (int k = 0; k < 10; k++) if (cond(g, "gun power", k, 0)) add(g, std::min(177 + k, 185), 2);
        }
    }
    if (n) LOG("PC sounds: %d events\n", n);
}

void Run::startFrame(int index) {
    LOG("== start frame %d\n", index);
    frameIndex = index;
    if (fr) { delete fr; fr = nullptr; }
    fr = new FrameDef();
    app->loadFrame(index, *fr);
    // reset state
    for (Obj* o : objects) { if (o->ext) { o->ext->destroy(this); delete o->ext; } delete o; }
    for (Obj* g : ghosts) delete g; ghosts.clear();
    quickAt.clear(); objects.clear(); destroyQueue.clear(); extObjs.clear(); qualOils.clear(); touched.clear();
    for (OIL* l : oilList) delete l;
    oils.clear(); oilList.clear(); oilFast.clear();
    timer = 0; loopCount = 0; evtCount = 0; zCounter = 0; winX = 0; winY = 0;
    timerEvents.clear(); forEachLists.clear(); forEachCur.clear();
    loopIndex.clear(); loopStopped.clear();
    grp.clear(); topList.clear(); childLists.clear(); loopTriggers.clear();
    startTriggers.clear(); endTriggers.clear(); codeTriggers.clear();
    layerVisible.assign(fr->layers.size(), true);
    for (size_t i = 0; i < fr->layers.size(); i++) layerVisible[i] = (fr->layers[i].options & 16) != 0 && !(fr->layers[i].options & 0x20000);   // 0x20000: hidden at start
    trigObj = trig2ndObj = nullptr;
    if (fr->randomSeed >= 0) rndSeed = (uint32_t)fr->randomSeed;

    // ---- build group structure
    auto& G = fr->groups;
    int n = (int)G.size();
    groupOwner.assign(n, -1);
    static bool fromMenu = false;
    if (gWorld && (index == 2 || index == 3)) fromMenu = true;
    if (gWorld && index == 5 && fromMenu) {
        // coming from the title / file screen: start in world 1, don't restore the saved position
        // (leaving a shop or a minigame still returns to where you were)
        fromMenu = false;
        for (auto& g : G) {
            bool x = false, area = false;
            for (auto& a : g.a) for (auto& pr : a.p) for (auto& t : pr.exp.toks) { if (t.s == "x") x = true; if (t.s == "area") area = true; }
            if (x && area) { g.a.clear(); LOG("world 1 start patch: ok\n"); break; }
        }
    }
    if (gWorld) { extern void applyPcText(int, std::vector<Group>&); applyPcText(index, G); pcSounds(app, index, G); portFixes(app, index, G); }
    fireGroups.clear();
    if (gWorld && index == 35) for (int k = 0; k < (int)G.size(); k++) {
        bool timer = false, shot = false;
        for (auto& c : G[k].c) if (c.code == CODE(-4, -8)) timer = true;
        for (auto& a : G[k].a) if (a.code == CODE(2, 29)) { OIDef* d = app->oi(a.oi); if (d && d->name == "Active") shot = true; }
        if (timer && shot) fireGroups.push_back(k);
    }
    if (gWorld && index == 5) {
        // RUN leaves "victory stage" at 1 with no enemies left, which the game reads as a win
        // (victory theme on the map, the character you ran from gets unlocked): clear it when running away
        const Evt* set = nullptr; int stage = -1;
        for (auto& g : G) {
            bool win = false; for (auto& a : g.a) if (a.code == CODE(-2, 12) && !a.p.empty() && a.p[0].s1 == 92) win = true;
            if (win) for (auto& a : g.a) if (a.type() >= 0 && a.p.size() == 1) { set = &a; stage = a.oi; break; }
            if (set) break;
        }
        const Evt* zero = nullptr;
        if (set) for (auto& g : G) for (auto& a : g.a) if (!zero && a.code == set->code && a.oi == stage && evalInt(a.p[0]) == 0) zero = &a;
        if (zero) {
            Evt clear = *zero;
            for (auto& g : G) for (auto& a : g.a) if (a.code == CODE(-2, 11) && !a.p.empty() && a.p[0].s1 == 118) { g.a.push_back(clear); break; }
        }
        LOG("run patch: %s\n", zero ? "ok" : "not found");
        // the swirls over stunned enemies stayed on the victory screen: they go with the last enemy
        const Evt* kill = nullptr; Group* none = nullptr;
        for (auto& g : G) {
            for (auto& a : g.a) if (a.code == CODE(2, 24)) { OIDef* d = app->oi(a.oi); if (d && d->name == "confused 2") kill = &a; }
            int v; OIDef* d = g.c.size() == 1 && g.c[0].code == CODE(2, -32) && !g.c[0].p.empty() && constant(g.c[0].p[0], v) && v == 0 && g.c[0].p[0].exp.cmp == 0 ? app->oi(g.c[0].oi) : nullptr;
            if (d && d->name == "target" && !none) none = &g;
        }
        if (kill && none) { Evt k = *kill; none->a.push_back(k); }
    }
    std::vector<int> gstack;
    for (int i = 0; i < n; i++) {
        Group& g = G[i];
        if (g.c.empty()) continue;
        int c0 = g.c[0].code;
        if (c0 == (int)0xFFF6FFFF) {           // GROUP (-10,-1)
            int gid = g.c[0].p.empty() ? i : g.c[0].p[0].s2;
            GroupInfo gi; gi.start = i; gi.parent = gstack.empty() ? -1 : gstack.back();
            gi.active = g.c[0].p.empty() ? true : !(g.c[0].p[0].s1 & 1);
            grp[gid] = gi;
            groupOwner[i] = gi.parent;
            gstack.push_back(gid);
        } else if (c0 == (int)0xFFF5FFFF) {    // ENDGROUP (-11,-1)
            if (!gstack.empty()) { grp[gstack.back()].end = i; gstack.pop_back(); }
            groupOwner[i] = gstack.empty() ? -1 : gstack.back();
        } else {
            groupOwner[i] = gstack.empty() ? -1 : gstack.back();
        }
    }
    for (auto& kv : grp) if (kv.second.end < 0) kv.second.end = n - 1;
    for (auto& kv : grp) recomputeGroup(kv.first);
    // children: parse lists
    std::function<int(int, std::vector<int>&)> parseChildren = [&](int pos, std::vector<int>& out) -> int {
        while (pos < n) {
            Group& g = G[pos];
            bool term = !g.c.empty() && g.c[0].code == (int)0xFFD6FFFF && g.c.size() == 1;
            if (term && (g.flags & 0x8000)) return pos + 1;
            out.push_back(pos);
            int next = pos + 1;
            if (g.flags & 0x40) {
                std::vector<int> ch;
                next = parseChildren(pos + 1, ch);
                childLists[pos] = ch;
            }
            pos = next;
        }
        return pos;
    };
    for (int i = 0; i < n;) {
        Group& g = G[i];
        if (g.flags & 0x8000) { i++; continue; }   // stray child
        topList.push_back(i);
        if (g.flags & 0x40) {
            std::vector<int> ch;
            int next = parseChildren(i + 1, ch);
            childLists[i] = ch;
            i = next;
        } else i++;
    }
    // triggers from top list (and children are evaluated in place)
    std::vector<int> mainList;
    for (int gi : topList) {
        Group& g = G[gi];
        if (g.c.empty()) continue;
        int c0 = g.c[0].code;
        if (c0 == (int)0xFFF0FFFF) { int id = g.c[0].p.empty() ? 0 : g.c[0].p[0].s1; loopTriggers[id].push_back(gi); }
        else if (c0 == (int)0xFFFFFFFD) startTriggers.push_back(gi);
        else if (c0 == (int)0xFFFEFFFD) endTriggers.push_back(gi);
        else if (isTriggerCode(c0)) codeTriggers[c0].push_back(gi);
        else {
            short lo = (short)(c0 & 0xFFFF); short hi = (short)(c0 >> 16);
            // object triggers: anim end (-2), ext conditions of ext objects that are triggers (handled by ext)
            if (lo >= 2 && hi == -2) codeTriggers[(-2 << 16)].push_back(gi);
            else if (lo >= 2 && (hi == -20 || hi == -21)) codeTriggers[hi << 16].push_back(gi);
            else if (lo >= 2 && hi == -41) { /* foreach loop body */ }
            else if (lo >= 32 && hi <= -81 && isExtTrigger(lo, -hi - 81)) codeTriggers[c0].push_back(gi);
            else mainList.push_back(gi);
        }
    }
    topList = mainList;
    if (ENVC("FNAF_GDUMP")) {
        for (int i = 0; i < n; i++) {
            bool inTop = std::find(topList.begin(), topList.end(), i) != topList.end();
            LOG("g#%d fl=%x c0=%08x own=%d top=%d nch=%d\n", i, G[i].flags, G[i].c.empty() ? 0 : G[i].c[0].code, groupOwner[i], inTop, childLists.count(i) ? (int)childLists[i].size() : -1);
        }
    }

    // ---- create frame objects
    // backdrops are drawn directly from LOs
    for (auto& lo : fr->los) {
        OIDef* d = app->oi(lo.oiHandle);
        if (!d || d->type < 2) continue;
        if (d->oeFlags & 131072) continue;   // don't create at start
        if (lo.parentType != 0) continue;
        createObject(lo.oiHandle, lo.x, lo.y, lo.layer, lo.handle);
    }
    if (gWorld && index == 41 && plat::optPcPlat) {   // Rainbow Adventure: four platforms that only the PC version has
        static const int at[][2] = {{2023, 246}, {2423, 246}, {2523, 446}, {5473, 396}};
        for (Obj* o : std::vector<Obj*>(objects.begin(), objects.end())) if (o->type == 2 && o->def->name == "Active 2" && o->x == 1123) {
            for (auto& p : at) createObject(o->oi, p[0], p[1], o->layer, -1);
            break;
        }
        // "mute voices" and its box: the Android version keeps them below the screen
        for (Obj* o : objects) { if (o->def->name == "Active 11" && o->y > 500) { o->x = 38; o->y = 466; } if (o->def->name == "Active 12" && o->y > 500) { o->x = 13; o->y = 467; } }
    }
    backdrops.clear();
    if (ENVC("FNAF_BKDLOG")) { std::map<int,int> tc; for (auto& lo : fr->los) { OIDef* d = app->oi(lo.oiHandle); tc[d ? d->type : -99]++; } for (auto& t : tc) LOG("los type %d x%d\n", t.first, t.second); }
    for (auto& lo : fr->los) {
        OIDef* d = app->oi(lo.oiHandle);
        if (!d || d->type >= 2) continue;
        Bkd b; b.x = lo.x; b.y = lo.y; b.layer = lo.layer; b.obstacle = d->obstacle; b.type = d->type; b.oi = d->handle; b.colMode = d->colMode;
        b.img = -1; b.color = d->c1; b.w = d->bcx; b.h = d->bcy;
        if (d->type == 1 || (d->type == 0 && d->fill == 3)) {
            b.img = d->bimg;
            const ImgInfo* ii = gfx::info(b.img);
            if (d->type == 0 && b.w > 0 && b.h > 0) b.tile = true;   // pattern-filled quick backdrop: tile over its own size
            else if (ii) { b.w = ii->w; b.h = ii->h; }
        }
        if (d->type == 0 && d->fill == 0 && b.img < 0) continue;
        { int eff = d->ink & 0xFFF; b.alpha = (d->ink & 0x1000) ? ((uint32_t)d->inkParam >> 24) & 0xFF : eff == 1 ? std::max(0, 255 - (int)d->inkParam * 2) : 255; b.add = eff == 9; }
        if (b.alpha <= 0) continue;
        if (ENVC("FNAF_BKDLOG")) LOG("bkd %s type=%d obst=%d pos=%d,%d size=%dx%d L%d img=%d\n", d->name.c_str(), d->type, d->obstacle, b.x, b.y, b.w, b.h, b.layer, b.img);
        backdrops.push_back(b);
    }
    {
        std::vector<int> imgs; collectFrameImages(imgs);
        if (gWorld) {   // FNaF World frames list far more pictures than fit in video memory: load what is on screen first
            std::vector<int> first; std::set<int> seen;
            auto take = [&](int h) { if (h >= 0 && seen.insert(h).second) first.push_back(h); };
            for (auto& b : backdrops) take(b.img);
            for (Obj* o : objects) take(o->img);
            for (Obj* o : objects) if (o->type == 7 && o->visible) for (int h : o->def->cframes) take(h);   // digits
            if (index != 5) {   // small scenes: the animations that start right away as well (a text box that opens), then whatever fits
                size_t sum = 0; for (int h : first) if (const ImgInfo* ii = gfx::info(h)) sum += ii->sz;
                auto more = [&](const std::vector<int>& v, size_t cap) {
                    size_t b = 0; for (int h : v) if (!seen.count(h)) if (const ImgInfo* ii = gfx::info(h)) b += ii->sz;
                    if (sum + b <= cap) { sum += b; for (int h : v) take(h); }
                };
                for (Obj* o : objects) if (o->hasAnim && o->visible && o->shown && o->raAnimDirOffset) more(o->raAnimDirOffset->frames, 8u << 20);
                std::map<size_t, std::vector<std::vector<int>>> rest;   // smallest objects first
                std::set<short> ois; for (auto& lo : fr->los) ois.insert(lo.oiHandle);
                for (auto& g : fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) ois.insert(p.cdpOi);
                for (short oi : ois) { std::set<int> one; addOiImages(app, oi, one); size_t b = 0; for (int h : one) if (const ImgInfo* ii = gfx::info(h)) b += ii->sz; if (b) rest[b].emplace_back(one.begin(), one.end()); }
                for (auto& r : rest) for (auto& v : r.second) more(v, 6u << 20);
            }
            imgs.swap(first);   // the rest loads in the background or as it appears (shorter black screens)
        }
        gfx::preload(imgs);
        // small screens (minigames, shops, foxy.exe): the background loader reads all their pictures ahead, so nothing
        // appears late or stops the game when it is first shown
        if (gWorld && index != 5) {
            std::vector<int> all; collectFrameImages(all); size_t total = 0;
            for (int h : all) if (const ImgInfo* ii = gfx::info(h)) total += ii->sz;
            if (total < (48u << 20)) gfx::want(all.data(), (int)all.size(), false);
        }
        // night intro screens: stream the office textures in the background
        if ((index == 2 || index == 7) && (int)app->frameOffsets.size() > 3) {
            FrameDef nf; app->loadFrame(3, nf);
            std::vector<int> next; collectFrameImagesOf(nf, next);
            gfx::prefetchAsync(next);
        }
    }
    nextFrame = -1;
    if (gWorld) buildQuick(); else { quick.clear(); quickAt.clear(); }
    if (const char* cs = ENVC("FNAF_CSET")) setCounters(cs);   // test helper: FNAF_CSET=name=value,... sets counters at frame start
}
void Run::setCounters(const std::string& all) {
    {
        std::string a; size_t p0 = 0;
        while (p0 <= all.size()) {
            size_t c = all.find(',', p0); a = all.substr(p0, c == std::string::npos ? std::string::npos : c - p0); p0 = c == std::string::npos ? all.size() + 1 : c + 1;
            size_t eq = a.find('=');
            if (eq != std::string::npos) { std::string nm = a.substr(0, eq); size_t dot = nm.rfind('.'); int val = atoi(a.c_str() + eq + 1);
                if (dot != std::string::npos) { int vi = atoi(nm.c_str() + dot + 1); nm.resize(dot); if (vi >= 900) { for (Obj* o : objects) if (o->def->name == nm) (vi == 900 ? o->x : o->y) = val; } else for (Obj* o : objects) if (o->def->name == nm && vi < (int)o->values.size()) o->values[vi] = Value(val); else if (o->def->name == nm) { o->values.resize(vi + 1, Value(0)); o->values[vi] = Value(val); } }
                else for (Obj* o : objects) if (o->type == 7 && o->def->name == nm) o->cval = Value(val); }
        }
    }
}

static void addOiImages(App* app, short oi, std::set<int>& imgs) {
    OIDef* d = app->oi(oi); if (!d) return;
    if (d->anims) for (auto* a : d->anims->anims) if (a) for (auto* dir : a->dirs) if (dir) for (int f : dir->frames) imgs.insert(f);
    for (int f : d->cframes) if (f >= 0) imgs.insert(f);
    if (d->type <= 1 && d->bimg >= 0) imgs.insert(d->bimg);
    if (d->type == 44 && d->extData.size() > 20) {
        Reader r(d->extData.data(), d->extData.size(), 0);
        r.s16(); r.s16(); r.s32(); r.s32(); r.skip(4); r.s32();
        if (d->extVersion == 2) { r.s16(); r.s16(); }
        int n = r.s16();
        for (int i = 0; i < n && r.p + 2 <= d->extData.size(); i++) imgs.insert(r.s16());
    }
}
void Run::collectFrameImages(std::vector<int>& out) { collectFrameImagesOf(*fr, out); }
void Run::collectFrameImagesOf(FrameDef& fr_, std::vector<int>& out) {
    FrameDef* fr = &fr_;
    std::set<int> imgs;
    for (auto& lo : fr->los) addOiImages(app, lo.oiHandle, imgs);
    if (ENVC("FNAF_IMGSTATS")) {
        std::set<short> seen;
        for (auto& lo : fr->los) {
            if (!seen.insert(lo.oiHandle).second) continue;
            std::set<int> one; addOiImages(app, lo.oiHandle, one);
            size_t b = 0; int t[4] = {0}; for (int h : one) { auto* ii = gfx::info(h); if (ii) { b += ii->sz; t[ii->tf & 3]++; } }
            if (b > 2000000) LOG("IMG %s n=%d %.1fMB tf1=%d tf2=%d tf3=%d\n", app->oi(lo.oiHandle)->name.c_str(), (int)one.size(), b / 1048576.0, t[1], t[2], t[3]);
        }
    }
    for (auto& g : fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) addOiImages(app, p.cdpOi, imgs);
    out.assign(imgs.begin(), imgs.end());
    if (ENVC("FNAF_SIZES")) {
        std::map<std::string, std::pair<int,size_t>> by; std::set<short> ois; size_t tot = 0; for (int h : out) if (auto* ii = gfx::info(h)) tot += ii->sz;
        for (auto& lo : fr->los) ois.insert(lo.oiHandle);
        for (auto& g : fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) ois.insert(p.cdpOi);
        for (short oi : ois) { std::set<int> one; addOiImages(app, oi, one); auto& e = by[app->oi(oi) ? app->oi(oi)->name : "?"]; for (int h : one) if (auto* ii = gfx::info(h)) { e.first++; e.second += ii->sz; } }
        LOG("SIZES total %d %.1fMB\n", (int)out.size(), tot / 1048576.0);
        for (auto& e : by) if (e.second.second > 20000) LOG("SIZE %7.1fKB n=%d %s\n", e.second.second / 1024.0, e.second.first, e.first.c_str());
    }
}

// gives a counter that is shared between scenes its value for the next one
void Run::setGlobalCounter(const char* name, int v) {
    for (short oi : named(name)) { OIDef* d = app->oi(oi); if (!d || !(d->flags & 4)) continue;
        auto& g = globals[oi]; if (g.empty()) g.resize(1);
        for (auto& e : g) e.cval = Value(v); }
}
void Run::saveGlobals() {
    globalsUsed.clear();
    std::map<short, std::vector<GlobSave>> fresh;
    for (Obj* o : objects) {
        if (o->dead || !(o->def->flags & 4)) continue;
        GlobSave g; g.values = o->values; g.strings = o->strings; g.flags = o->flags; g.cval = o->cval; g.text = o->text;
        fresh[o->oi].push_back(g);
    }
    for (auto& kv : fresh) globals[kv.first] = kv.second;   // keep data of globals absent from this frame
}

void Run::endFrame() {
    saveGlobals();
    curTrigger = 1; runTrigger(endTriggers); curTrigger = 0;
    for (Obj* o : objects) if (o->ext) o->ext->endLoop(this);
}

void Run::recomputeGroup(int gid) {
    auto it = grp.find(gid);
    if (it == grp.end()) return;
    auto& G = fr->groups;
    for (int i = it->second.start; i <= it->second.end && i < (int)G.size(); i++) {
        // active only if all owning groups active
        int own = (i == it->second.start) ? it->second.parent : groupOwner[i];
        bool act = true;
        if (i != it->second.start) {
            for (int g2 = own; g2 >= 0; g2 = grp[g2].parent) if (!grp[g2].active) { act = false; break; }
        } else {
            for (int g2 = own; g2 >= 0; g2 = grp[g2].parent) if (!grp[g2].active) { act = false; break; }
        }
        bool was = !(G[i].flags & 0x4000);
        if (act) G[i].flags &= ~0x4000; else G[i].flags |= 0x4000;
        if (act && !was) { G[i].flags &= ~(1 | 2); G[i].inhibit = 0; }   // reset once / notalways
    }
}

void Run::activateGroup(int gid, bool on) {
    auto it = grp.find(gid);
    if (it == grp.end()) return;
    if (it->second.active == on) return;
    it->second.active = on;
    recomputeGroup(gid);
    if (on) {
        // reset "once" flags inside
        auto& G = fr->groups;
        for (int i = it->second.start; i <= it->second.end; i++) {
            G[i].flags &= ~1;
            for (auto& c : G[i].c) if (c.code == (int)0xFFF8FFFC || c.code == (int)0xFFF8FFFD) for (auto& p : c.p) if (p.code == 25) { p.i2 = 0; }
        }
    }
}

// ------------------------------------------------------------ selection
std::vector<Obj*>& Run::selected(OIL* l) {
    if (l->selStamp != evtCount) {
        stamp(l);
        l->sel.clear();
        for (Obj* o : l->objs) if (!o->dead) l->sel.push_back(o);
    }
    return l->sel;
}
int Run::selCount(short oi) {
    int n = 0;
    for (OIL* l : oilsOf(oi)) {
        // Fusion: an object destroyed in this loop still counts until the loop ends (it is removed at the end),
        // unless an earlier condition of this event has narrowed the selection. FNaF World relies on it.
        if (gWorld && l->selStamp != evtCount) n += (int)l->objs.size();
        else n += (int)selected(l).size();
    }
    return n;
}
Obj* Run::firstSelected(short oi) {
    for (OIL* l : oilsOf(oi)) { auto& s = selected(l); if (!s.empty()) return s[0]; }
    return nullptr;
}
void Run::setSelection(short oi, const std::vector<Obj*>& v) {
    for (OIL* l : oilsOf(oi)) {
        stamp(l); l->sel.clear();
        for (Obj* o : v) if (o->oil == l) l->sel.push_back(o);
    }
}
Obj* Run::exprObject(short oi) {
    const std::vector<OIL*>& ls = oilsOf(oi);
    if (actionOn) {
        if (actObj && (actObj->oi == oi || (oi < 0 && actOil && std::find(ls.begin(), ls.end(), actOil) != ls.end()))) return actObj;
        size_t n = 0; for (OIL* l : ls) n += selected(l).size();
        if (n) { size_t k = actionLoopIdx % n; for (OIL* l : ls) { if (k < l->sel.size()) return l->sel[k]; k -= l->sel.size(); } }
        for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) return o;
        return nullptr;
    }
    for (OIL* l : ls) if (l->selStamp == evtCount && !l->sel.empty()) return l->sel[0];
    for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) return o;
    return nullptr;
}

// ------------------------------------------------------------ expressions
Value Run::evalExpr(const Expr& e) {
    if (e.toks.size() == 2 && e.toks[0].code == 0xFFFF) return Value(e.toks[0].iv);   // a plain number
    auto* saveT = toks; size_t saveK = tk;
    toks = &e.toks; tk = 0;
    Value v = getExpression();
    toks = saveT; tk = saveK;
    return v;
}
int Run::evalInt(Param& p) {
    int k; if (constant(p, k)) return k;
    return evalExpr(p.exp).getInt();
}
double Run::evalDbl(Param& p) { if (!p.hasExp) return p.s1; return evalExpr(p.exp).getDouble(); }
std::string Run::evalStr(Param& p) {
    if (!p.hasExp) return p.str;
    Value v = evalExpr(p.exp);
    if (v.t == Value::STR) return *v.ps;
    if (v.t == Value::INT) return std::to_string(v.i);
    return fmt_double(v.d);
}

static inline bool isOperator(int code) { return code > 0 && code < 0x140000; }

Value Run::getExpression() {
    // operator-precedence evaluation identical to the Fusion runtime
    Value first = evalToken();
    tk++;
    if (!isOperator((*toks)[tk].code)) return first;   // fast path: a single value
    std::vector<Value> vals; std::vector<int> ops;
    vals.reserve(4); ops.reserve(4);
    vals.push_back(std::move(first));
    auto apply = [&]() {
        int op = ops.back(); ops.pop_back();
        Value b = vals.back(); vals.pop_back();
        Value& a = vals.back();
        switch (op >> 16) {
            case 2: a = vAdd(a, b); break;
            case 4: a = vSub(a, b); break;
            case 6: a = vMul(a, b); break;
            case 8: a = vDiv(a, b); break;
            case 10: a = vMod(a, b); break;
            case 12: a = vPow(a, b); break;
            case 14: a = Value(a.getInt() & b.getInt()); break;
            case 16: a = Value(a.getInt() | b.getInt()); break;
            case 18: a = Value(a.getInt() ^ b.getInt()); break;
        }
    };
    while (true) {
        int code = (*toks)[tk].code;
        if (!isOperator(code)) {
            while (!ops.empty()) apply();
            return vals.back();
        }
        while (!ops.empty() && code <= ops.back()) apply();
        ops.push_back(code);
        tk++;
        vals.push_back(evalToken());
        tk++;
    }
}

Value Run::nextParam() {
    tk++;
    return getExpression();
}

Value extExpression(Run* rh, Obj* o, int num);   // ext.cpp
Value sysExpression(Run* rh, const Tok& t, bool& handled);

Value Run::evalToken() {
    const Tok& t = (*toks)[tk];
    int code = t.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    if (code == 0) return Value(0);
    if (code == 0x00040000) { // MINUS unary (op code 4 as operand)
        tk++; Value v = evalToken();
        if (v.t == Value::INT) v.i = -v.i; else if (v.t == Value::DBL) v.d = -v.d;
        return v;
    }
    if (lo == -1) {
        switch (hi) {
            case 0: return Value(t.iv);                 // LONG
            case 3: return Value(t.s);                  // STRING
            case 23: return Value(t.dv);                // DOUBLE
            case 24: return t.num >= 0 && t.num < (int)gvals.size() ? gvals[t.num] : Value(0);   // global value
            case 50: return t.num >= 0 && t.num < (int)gstrs.size() ? Value(gstrs[t.num]) : Value("");
            case -1: { tk++; Value v = getExpression(); return v; }   // ( ... )
            case 1: { Value v = nextParam(); return Value(random(v.getInt())); }
            case 4: {   // STR$
                Value v = nextParam();
                if (v.t == Value::INT) return Value(std::to_string(v.i));
                if (v.t == Value::DBL) return Value(fmt_double(v.d));
                return Value("");
            }
            case 5: {   // VAL
                Value v = nextParam(); std::string s = v.getString();
                if (s.find('.') != std::string::npos) return Value(atof(s.c_str()));
                return Value(atoi(s.c_str()));
            }
            case 22: { Value v = nextParam(); return Value((int)v.getString().size()); }
            case 19: { std::string a = nextParam().getString(); int n = nextParam().getInt(); return Value(a.substr(0, (size_t)std::max(0, std::min(n, (int)a.size())))); }   // LEFT$
            case 20: { std::string a = nextParam().getString(); int n = std::max(0, std::min(nextParam().getInt(), (int)a.size())); return Value(a.substr(a.size() - n)); }   // RIGHT$
            case 21: { std::string a = nextParam().getString(); int st = nextParam().getInt(), n = nextParam().getInt();   // MID$
                       if (st < 0) st = 0; if (st >= (int)a.size() || n <= 0) return Value(std::string()); return Value(a.substr(st, n)); }
            case 40: case 41: {  // MIN / MAX
                Value a = nextParam(); Value b = nextParam();
                bool mx = hi == 41;
                if (a.t == Value::DBL || b.t == Value::DBL) { double x = a.getDouble(), y = b.getDouble(); return Value(mx ? std::max(x, y) : std::min(x, y)); }
                return Value(mx ? std::max(a.getInt(), b.getInt()) : std::min(a.getInt(), b.getInt()));
            }
            case 46: { // loop index by id
                return Value(loopIndex.count(t.num) ? loopIndex[t.num] : 0);
            }
            case 47: return Value(std::string("\r\n"));
            case 59: { Value a = nextParam(); Value b = nextParam(); return Value(atan2(a.getDouble(), b.getDouble()) * 180.0 / M_PI); }
            case 60: return Value(0);
            case 61: return Value(std::string(""));
            case 62: {
                Value a = nextParam(), b = nextParam(), c = nextParam(), d = nextParam();
                double dx = c.getDouble() - a.getDouble(), dy = d.getDouble() - b.getDouble();
                return Value(sqrt(dx * dx + dy * dy));
            }
            default: break;
        }
    }
    bool handled = false;
    Value v = sysExpression(this, t, handled);
    if (handled) return v;
    if (lo >= 2 || lo == -7) {
        Obj* o = exprObject(t.oi);
        // common object expressions
        if (lo < 32 || hi < 80) {
            switch (hi) {
                case 1: return Value(o ? o->y + offY(o) : 0);
                case 2: return Value(o ? o->raAnimFrame : 0);
                case 3: return Value(o ? o->rcSpeed : 0);
                case 15: { int n = 0; for (OIL* l : oilsOf(t.oi)) for (Obj* q : l->objs) if (gWorld || !q->dead) n++; return Value(n); }
                case 6: return Value(o ? o->rcDir : 0);
                case 7: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(a); }
                case 8: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(c); }
                case 9: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(b); }
                case 10: { if (!o) return Value(0); int a, b, c, d; bbox(o, a, b, c, d); return Value(d); }
                case 11: return Value(o ? o->x + offX(o) : 0);
                case 12: return Value(o ? o->number : 0);
                case 14: return Value(o ? o->raAnimOn : 0);
                case 16: { if (!o) return Value(0); Value* p = objValue(o, t.num); return p ? *p : Value(0); }
                case 19: { if (!o) return Value(""); std::string* s = objString(o, t.num); return Value(s ? *s : std::string("")); }
                case 20: { if (o) { auto it = app->fonts.find(o->textFont); if (it != app->fonts.end()) return Value(it->second.face); } return Value(std::string("Arial")); }
                case 21: { if (!o) return Value(0); auto it = app->fonts.find(o->textFont); return Value(it != app->fonts.end() ? it->second.height : 12); }
                case 27: return Value(o ? o->blend : 0);
                case 30: { Value i = nextParam(); if (!o) return Value(0); Value* p = objValue(o, i.getInt()); return p ? *p : Value(0); }
                case 31: { Value i = nextParam(); if (!o) return Value(""); std::string* s = objString(o, i.getInt()); return Value(s ? *s : std::string("")); }
                case 40: return Value(o ? objWidth(o) : 0);
                case 41: return Value(o ? objHeight(o) : 0);
                default: break;
            }
        }
        if (lo == 2 && hi == 81) return Value((double)(o ? o->scaleX : 1));
        if (lo == 2 && hi == 82) return Value((double)(o ? o->scaleY : 1));
        if (lo == 2 && hi == 83) return Value((double)(o ? o->angle : 0));
        if (lo == 3) {   // string object
            if (hi == 81) return Value(o ? o->text : std::string(""));
            if (hi == 82) {
                Value i = nextParam(); if (!o) return Value("");
                int k = i.getInt(); auto& T = o->def->texts;
                if (k < 0) return Value(o->text);
                if (T.empty()) return Value("");
                if (k >= (int)T.size()) k = (int)T.size() - 1;
                return Value(T[k].text);
            }
            if (hi == 80) return Value(o ? o->textCur : 0);
        }
        if (lo == 7) {   // counter
            if (hi == 80) return o ? o->cval : Value(0);
            if (hi == 81) return Value(o ? o->cmin : 0);
            if (hi == 82) return Value(o ? o->cmax : 0);
        }
        if (lo >= 32) {
            if (ENVC("FNAF_EXPDBG")) LOG("ext exp lo=%d hi=%d o=%p ext=%p tk=%d\n", lo, hi, (void*)o, o ? (void*)o->ext : nullptr, (int)tk);
            if (!o || !o->ext) {
                // no instance in this frame: still consume the parameters, which run up to the closing ")"
                auto isEnd = [&](int c) { return c == 0 || (isOperator(c) && (c & 0xFFFF) == 0) || c == (int)0xFFFEFFFF || c == (int)0xFFFDFFFF; };
                if (tk + 1 < toks->size() && !isEnd((*toks)[tk + 1].code)) {
                    for (int guard = 0; guard < 16; guard++) { nextParam(); if (tk >= toks->size() || (*toks)[tk].code != (int)0xFFFDFFFF) break; }
                }
                return Value(0);
            }
            return extExpression(this, o, hi - 80);
        }
    }
    { std::string ctx; for (size_t q = 0; q < toks->size(); q++) { char b[24]; snprintf(b, sizeof b, "%s%d/%d", q == tk ? " *" : " ", (short)((*toks)[q].code & 0xFFFF), (short)((*toks)[q].code >> 16)); ctx += b; } LOG("unknown expression token %d/%d in:%s\n", lo, hi, ctx.c_str()); }
    return Value(0);
}

// ------------------------------------------------------------ geometry
int Run::objWidth(Obj* o) {
    if (o->type == 2 || o->type >= 32) { if (o->img >= 0) return (int)(o->imgW * fabsf(o->scaleX)); return o->boxW; }
    return o->boxW;
}
int Run::objHeight(Obj* o) {
    if (o->type == 2 || o->type >= 32) { if (o->img >= 0) return (int)(o->imgH * fabsf(o->scaleY)); return o->boxH; }
    return o->boxH;
}
void Run::bbox(Obj* o, int& x1, int& y1, int& x2, int& y2) {
    bboxRaw(o, x1, y1, x2, y2);
    if (o->def->oeFlags & 2048) { x1 += winX; x2 += winX; y1 += winY; y2 += winY; }
}
void Run::bboxRaw(Obj* o, int& x1, int& y1, int& x2, int& y2) {
    if ((o->type == 2 || o->type >= 32) && o->img >= 0) {
        float sx = o->scaleX, sy = o->scaleY;
        if (sx == 1 && sy == 1 && o->angle == 0) { x1 = o->x - o->hotX; y1 = o->y - o->hotY; x2 = x1 + o->imgW; y2 = y1 + o->imgH; return; }
        float l = o->x - o->hotX * sx, r = l + o->imgW * sx;
        float t = o->y - o->hotY * sy, b = t + o->imgH * sy;
        if (l > r) std::swap(l, r);
        if (t > b) std::swap(t, b);
        if (o->angle != 0) {
            // rotate corners around hotspot
            float a = -o->angle * (float)M_PI / 180.f, c = cosf(a), s = sinf(a);
            float xs[4] = {l, r, r, l}, ys[4] = {t, t, b, b};
            float mnx = 1e9f, mny = 1e9f, mxx = -1e9f, mxy = -1e9f;
            for (int i = 0; i < 4; i++) {
                float dx = xs[i] - o->x, dy = ys[i] - o->y;
                float nx = o->x + dx * c - dy * s, ny = o->y + dx * s + dy * c;
                mnx = std::min(mnx, nx); mxx = std::max(mxx, nx); mny = std::min(mny, ny); mxy = std::max(mxy, ny);
            }
            l = mnx; r = mxx; t = mny; b = mxy;
        }
        x1 = (int)floorf(l); y1 = (int)floorf(t); x2 = (int)floorf(r); y2 = (int)floorf(b);
        return;
    }
    if (o->type == 3) {
        int w = o->boxW, h = o->boxH;
        x1 = o->x; y1 = o->y; x2 = o->x + w; y2 = o->y + h; return;
    }
    if (gWorld && o->type == 7 && o->def->dtype == 1 && !o->def->cframes.empty()) {
        // digits counter: the runtime's rectangle ends at the object's position (x - width .. x, y - height .. y)
        std::string sv = o->cval.t == Value::DBL ? fmt_double(o->cval.d) : std::to_string(o->cval.getInt());
        int tw = 0, th = 0;
        for (char ch : sv) {
            int idx = ch >= '0' && ch <= '9' ? ch - '0' : ch == '-' ? 10 : ch == '+' ? 11 : ch == '.' ? 12 : ch == 'e' ? 13 : -1;
            if (idx < 0 || idx >= (int)o->def->cframes.size() || o->def->cframes[idx] < 0) continue;
            if (const ImgInfo* ii = gfx::info(o->def->cframes[idx])) { tw += ii->w; th = std::max(th, ii->h); }
        }
        x1 = o->x - tw; y1 = o->y - th; x2 = o->x; y2 = o->y; return;
    }
    x1 = o->x; y1 = o->y; x2 = o->x + o->boxW; y2 = o->y + o->boxH;
}
// for each screen column (or row): which column of the picture's opacity table it falls on, -1 = outside
static void maskLine(std::vector<int>& out, int from, int to, int step, int org, float scale, int hot, int size, int tsize) {
    out.clear();
    for (int v = from; v < to; v += step) {
        int p = scale == 1 ? v - org + hot : (int)floorf((v - org) / scale + hot);
        out.push_back(p < 0 || p >= size ? -1 : tsize == size ? p : p * tsize / size);
    }
}
static bool fineObj(Obj* o) { return (o->type == 2 || o->type == 44) && o->img >= 0 && o->angle == 0 && o->scaleX != 0 && o->scaleY != 0 && !(o->def->flags2 & 4); }
bool Run::collide(Obj* a, Obj* b) {
    if (a == b || a->dead || b->dead) return false;
    if (a->layer != b->layer) return false;
    int ax1, ay1, ax2, ay2, bx1, by1, bx2, by2;
    bbox(a, ax1, ay1, ax2, ay2); bbox(b, bx1, by1, bx2, by2);
    if (ax2 <= bx1 || bx2 <= ax1 || ay2 <= by1 || by2 <= ay1) return false;
    // fine (mask) collision, like Fusion's default for actives
    bool fa = fineObj(a), fb = fineObj(b);
    if (!fa && !fb) return true;
    int x1 = std::max(ax1, bx1), x2 = std::min(ax2, bx2), y1 = std::max(ay1, by1), y2 = std::min(ay2, by2);
    int aox = a->x + ((a->def->oeFlags & 2048) ? winX : 0), aoy = a->y + ((a->def->oeFlags & 2048) ? winY : 0);
    int box_ = b->x + ((b->def->oeFlags & 2048) ? winX : 0), boy = b->y + ((b->def->oeFlags & 2048) ? winY : 0);
    int step = ((x2 - x1) * (y2 - y1) > 40000) ? 2 : 1;
    const ImgInfo *ia = nullptr, *ib = nullptr; const uint8_t *ma = nullptr, *mb = nullptr;
    if (fa) { ia = gfx::info(a->img); if (!ia) return false; }
    if (fb) { ib = gfx::info(b->img); if (!ib) return false; }
    if (fa) gfx::maskOf(a->img);
    if (fb) mb = gfx::maskOf(b->img);
    if (fa) ma = gfx::maskOf(a->img);   // null: a picture without transparency
    static std::vector<int> axs, ays, bxs, bys;
    if (fa) { maskLine(axs, x1, x2, step, aox, a->scaleX, a->hotX, ia->w, ia->tw); maskLine(ays, y1, y2, step, aoy, a->scaleY, a->hotY, ia->h, ia->th); }
    if (fb) { maskLine(bxs, x1, x2, step, box_, b->scaleX, b->hotX, ib->w, ib->tw); maskLine(bys, y1, y2, step, boy, b->scaleY, b->hotY, ib->h, ib->th); }
    int nx = (x2 - x1 + step - 1) / step, ny = (y2 - y1 + step - 1) / step;
    for (int j = 0; j < ny; j++) {
        if ((fa && ays[j] < 0) || (fb && bys[j] < 0)) continue;
        const uint8_t* ra = ma ? ma + (size_t)ays[j] * ia->tw : nullptr; const uint8_t* rb = mb ? mb + (size_t)bys[j] * ib->tw : nullptr;
        for (int i = 0; i < nx; i++) {
            if (fa && (axs[i] < 0 || (ra && ra[axs[i]] <= 8))) continue;
            if (fb && (bxs[i] < 0 || (rb && rb[bxs[i]] <= 8))) continue;
            return true;
        }
    }
    return false;
}
bool Run::pointIn(Obj* o, int px, int py) {
    int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
    if (px < x1 || px >= x2 || py < y1 || py >= y2) return false;
    if ((o->type == 2) && o->img >= 0 && o->angle == 0 && o->scaleX != 0 && o->scaleY != 0) {
        int ox = o->x + ((o->def->oeFlags & 2048) ? winX : 0), oy = o->y + ((o->def->oeFlags & 2048) ? winY : 0);
        int lx = (int)((px - ox) / o->scaleX + o->hotX), ly = (int)((py - oy) / o->scaleY + o->hotY);
        return gfx::alphaAt(o->img, lx, ly);
    }
    return true;
}

// ------------------------------------------------------------ animation (port of CRAni.animIn)
void Run::updateAnim(Obj* o, bool advance) {
    if (!o->hasAnim) return;
    AnimHeader* ah = o->def->anims;
    int speed = o->rcSpeed;
    int anim = o->rcAnim;
    if (o->raAnimSpeedForced) speed = o->raAnimSpeedForced - 1;
    if (anim == 1) { if (speed == 0) anim = 0; if (speed >= 75) anim = 2; }
    if (o->raAnimForced) anim = o->raAnimForced - 1;
    if (anim != o->raAnimOn) {
        o->raAnimOn = anim;
        int a = anim;
        if (a >= ah->nAnim) a = ah->nAnim - 1;
        // pick existing anim (Fusion fills missing ones at load time)
        Anim* an = (a >= 0 && a < (int)ah->anims.size()) ? ah->anims[a] : nullptr;
        if (!an) { for (auto* x : ah->anims) if (x) { an = x; break; } }
        if (an != o->raAnimOffset) {
            o->raAnimOffset = an; o->raAnimDir = -1; o->raAnimFrame = 0;
            if (!(o->def->oeFlags & 1048576)) o->raAnimCounter = 0;
        }
    }
    if (!o->raAnimOffset) return;
    int dir = o->rcDir % 32; if (dir < 0) dir += 32;
    if (o->raAnimDirForced) dir = o->raAnimDirForced - 1;
    if (o->raAnimDir != dir) {
        o->raAnimDir = dir;
        AnimDir* ad = o->raAnimOffset->dirs[dir];
        if (!ad) {
            // nearest existing direction
            int best = -1, bd = 99;
            for (int k = 0; k < 32; k++) if (o->raAnimOffset->dirs[k]) {
                int d = abs(k - dir); d = std::min(d, 32 - d);
                if (d < bd) { bd = d; best = k; }
            }
            ad = best >= 0 ? o->raAnimOffset->dirs[best] : nullptr;
        } else o->raAnimPreviousDir = dir;
        if (!ad) return;
        if (o->raAnimDirOffset != ad) {
            o->raAnimDirOffset = ad;
            o->raAnimRepeat = ad->repeat; o->raAnimRepeatLoop = ad->repeatFrame;
            if (ad->minSpeed != o->raAnimMinSpeed || ad->maxSpeed != o->raAnimMaxSpeed) {
                o->raAnimMinSpeed = ad->minSpeed; o->raAnimMaxSpeed = ad->maxSpeed;
                o->raAnimDeltaSpeed = ad->maxSpeed - ad->minSpeed; o->raAnimDelta = ad->minSpeed; o->raAnimSpeed = -1;
            }
            int nf = (int)ad->frames.size();
            o->raAnimNumberOfFrame = nf;
            if (o->raAnimFrameForced && o->raAnimFrameForced - 1 >= nf) o->raAnimFrameForced = 0;
            if (o->raAnimFrame >= nf) o->raAnimFrame = 0;
            if (!o->raAnimStopped && nf > 0) o->setImage(ad->frames[o->raAnimFrame]);
            if (o->raAnimNumberOfFrame == 1) {
                if (o->raAnimMinSpeed == 0) o->raAnimNumberOfFrame = 0;
                return;
            }
        }
    }
    if (!advance && o->raAnimFrameForced == 0) return;
    if (o->raAnimNumberOfFrame == 0) return;
    AnimDir* ad = o->raAnimDirOffset;
    if (!ad || ad->frames.empty()) return;
    int dspeed = o->raAnimDeltaSpeed;
    if (speed != o->raAnimSpeed) {
        o->raAnimSpeed = speed;
        if (dspeed == 0) {
            o->raAnimDelta = o->raAnimMinSpeed;
            if (o->raAnimSpeedForced) o->raAnimDelta = o->raAnimSpeedForced - 1;
        } else {
            int r = o->rcMaxSpeed - o->rcMinSpeed;
            if (r != 0) o->raAnimDelta = std::min(dspeed * speed / r + o->raAnimMinSpeed, o->raAnimMaxSpeed);
            else if (o->raAnimSpeedForced) o->raAnimDelta = std::min(dspeed * speed / 100 + o->raAnimMinSpeed, o->raAnimMaxSpeed);
            else o->raAnimDelta = dspeed / 2 + o->raAnimMinSpeed;
        }
    }
    int frame;
    if (o->raAnimFrameForced == 0) {
        int delta = o->raAnimDelta;
        if (delta == 0 || o->raAnimStopped) return;
        int counter = o->raAnimCounter + delta;
        frame = o->raAnimFrame;
        while (counter > 100) {
            counter -= 100;
            frame++;
            if (frame >= o->raAnimNumberOfFrame) {
                frame = o->raAnimRepeatLoop;
                if (o->raAnimRepeat != 0) {
                    o->raAnimRepeat--;
                    if (o->raAnimRepeat == 0) {
                        o->raAnimFrame = std::max(0, o->raAnimNumberOfFrame - 1);
                        o->raAnimNumberOfFrame = 0;
                        if (o->raAnimForced) { o->raAnimForced = 0; o->raAnimDirForced = 0; o->raAnimSpeedForced = 0; }
                        if (o->raAnimFrame < (int)ad->frames.size()) o->setImage(ad->frames[o->raAnimFrame]);
                        o->raAnimCounter = counter;
                        fireObjectTrigger((-2 << 16) | (o->type & 0xFFFF), o, o->raAnimOn);
                        return;
                    }
                }
            }
        }
        o->raAnimCounter = counter;
    } else frame = o->raAnimFrameForced - 1;
    if (frame >= (int)ad->frames.size()) frame = (int)ad->frames.size() - 1;
    if (frame < 0) frame = 0;
    o->raAnimFrame = frame;
    o->setImage(ad->frames[frame]);
}

void Run::animate(Obj* o) { updateAnim(o, true); }

// ------------------------------------------------------------ path movement (port of CMovePath)
void Run::pathGo(Obj* o, int i) {
    MoveDef* m = o->mv;
    if (i >= (int)m->steps.size()) { pathStop(o); return; }
    PathStep& st = m->steps[i];
    o->pathStep = i;
    o->mtPause = st.pause;
    o->mtCos = st.cosinus; o->mtSin = st.sinus;
    const int sg = o->mtBack ? -1 : 1;
    o->mtCos = st.cosinus * sg; o->mtSin = st.sinus * sg;
    o->mtXO = o->x; o->mtYO = o->y; o->mtXD = o->x + st.dx * sg; o->mtYD = o->y + st.dy * sg;
    o->rcDir = o->mtBack ? (st.dir + 16) & 31 : st.dir;
    o->mtLen = st.length;
    int sp = st.speed;
    if (o->mtPause) { o->mtPause *= 20; sp |= 32768; o->mtStopSpeed = sp; }
    if (o->mtStopSpeed) sp = 0;
    o->mtSpeed = sp & 255;
    o->mtCalc = 0;
}
void Run::selectMove(Obj* o, int idx) {
    OIDef* d = o->def; if (!d || idx < 0 || idx >= (int)d->moves.size()) return;
    o->mv = &d->moves[idx]; o->mvType = o->mv->type; o->mtStopSpeed = 0; o->mtPause = 0; o->ballFX = o->ballFY = 0;
    if (ENVC("FNAF_MVLOG")) LOG("selectMove %s idx=%d type=%d steps=%d loop=%d rev=%d repos=%d atStart=%d at %d,%d\n", d->name.c_str(), idx, o->mv->type, (int)o->mv->steps.size(), o->mv->mtLoop, o->mv->mtReverse, o->mv->mtRepos, o->mv->moveAtStart, o->x, o->y);
    unsigned m = (unsigned)o->mv->dirAtStart; std::vector<int> ds;
    for (int k = 0; k < 32; k++) if ((m >> k) & 1) ds.push_back(k);
    if (!ds.empty()) o->rcDir = ds[random((int)ds.size())];
    if (o->mv->type == 4) { o->ballSpeed = o->mv->mbSpeed << 8; o->rcSpeed = o->mv->mbSpeed; o->mvStopped = !o->mv->moveAtStart;
        if (o->mvStopped) { o->ballStop = o->rcSpeed | 0x8000; o->rcSpeed = 0; o->ballSpeed = 0; } }
    else if (o->mv->type == 5 && !o->mv->steps.empty()) { o->mtXS = o->x; o->mtYS = o->y; o->mvStopped = false; o->mtBack = false; pathGo(o, 0); if (!o->mv->moveAtStart) pathStop(o); }
    else { o->rcSpeed = 0; o->mvStopped = true; }
    updateAnim(o, false);
}
void Run::pathStop(Obj* o) { if (!o->mtStopSpeed) o->mtStopSpeed = o->mtSpeed | 32768; o->mtSpeed = 0; }
void Run::pathStart(Obj* o) { if (o->mtStopSpeed & 32768) { o->mtSpeed = o->mtStopSpeed & 32767; o->mtPause = 0; o->mtStopSpeed = 0; } }

static const int kCos32[32] = {256, 251, 236, 212, 181, 142, 97, 49, 0, -49, -97, -142, -181, -212, -236, -251, -256, -251, -236, -212, -181, -142, -97, -49, 0, 49, 97, 142, 181, 212, 236, 251};
static const int kSin32[32] = {0, -49, -97, -142, -181, -212, -236, -251, -256, -251, -236, -212, -181, -142, -97, -49, 0, 49, 97, 142, 181, 212, 236, 251, 256, 251, 236, 212, 181, 142, 97, 49};
static int accelerator(int v) {
    static const int acc[] = {2, 3, 4, 6, 8, 10, 12, 16, 20, 24, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 144, 160, 176, 192, 208, 224, 240, 256, 272, 288, 320, 336, 352, 368, 384, 400, 416, 432, 448, 480, 512, 544, 560, 592, 624, 640, 672, 688, 720, 736, 768, 784, 816, 848, 864, 896, 928, 944, 976, 992, 1024, 1120, 1216, 1312, 1440, 1536, 1632, 1728, 1824, 1952, 2048, 2240, 2432, 2688, 2880, 3072, 3264, 3456, 3712, 3904, 4096, 6544, 4914, 5216, 5732, 6144, 6553, 6962, 7366, 7780, 8192, 9836, 11672, 13316, 14960, 16604, 18248, 19892, 21504, 25600, 30720};
    if (v < 0) return 0;
    return v <= 100 && v < (int)(sizeof acc / sizeof acc[0]) ? acc[v] : v << 8;
}
// bouncing-ball movement (Fusion CMoveBall), without obstacle bounces (the game never bounces)
void Run::moveBall(Obj* o) {
    double coef = timerDelta / (1000.0 / 60.0);
    int dec = o->mv->mbDecelerate ? accelerator(o->mv->mbDecelerate) : 0;
    if (dec && o->ballSpeed > 0) {
        o->ballSpeed = std::max(0, o->ballSpeed - (int)(dec * coef));
        o->rcSpeed = o->ballSpeed >> 8;
    }
    if (o->rcSpeed <= 0) return;
    int d = o->rcDir & 31;
    double dist = o->rcSpeed * coef / 8.0;   // pixels this frame (speed 8 = 1 px per 1/60 s)
    o->ballFX += kCos32[d] * dist / 256.0; o->ballFY += kSin32[d] * dist / 256.0;
    int ix = (int)o->ballFX, iy = (int)o->ballFY;
    o->x += ix; o->y += iy; o->ballFX -= ix; o->ballFY -= iy;
}
void Run::moveObjects() {
    if (const char* wn = ENVC("FNAF_WATCH")) { static int lastT = -1000; if ((int)timer < lastT) lastT = -1000; if ((int)timer - lastT >= 100) { lastT = (int)timer; for (Obj* q : objects) if (!q->dead && q->def->name == wn) LOG("t=%d watch %s %d,%d L%d dir=%d spd=%d mv=%d vis=%d shown=%d img=%d anim=%d v1=%g v2=%g\n", (int)timer, wn, q->x, q->y, q->layer, q->rcDir, q->rcSpeed, q->mv ? q->mv->type : -1, q->visible, q->shown, q->img, q->raAnimOn, q->values.size() > 1 ? q->values[1].getDouble() : 0, q->values.size() > 11 ? q->values[11].getDouble() : 0); } }
    if (const char* pk = ENVC("FNAF_POKE")) { static bool done = false; char nm[64]; int i1, v1, i2, v2, t; if (!done && sscanf(pk, "%63[^:]:%d=%d;%d=%d@%d", nm, &i1, &v1, &i2, &v2, &t) == 6 && (int)timer >= t) { done = true; for (Obj* q : objects) if (!q->dead && q->def->name == nm) { if ((int)q->values.size() <= std::max(i1, i2)) q->values.resize(std::max(i1, i2) + 1); q->values[i1] = Value(v1); q->values[i2] = Value(v2); } } }
    for (size_t k = 0; k < objects.size(); k++) {
        Obj* o = objects[k];
        if (!o->dead && o->flashMs > 0) { o->flashAcc += (int)timerDelta; if (o->flashAcc >= o->flashMs) { o->flashAcc = 0; o->shown = !o->shown; } }
        if (o->dead || !o->mv) continue;
        // like Fusion: what a movement drives shows its "walking" animation (number 1) while it has speed, "stopped" (0)
        // when it stands. The game asks for it: Munchies counts as arrived only then.
        if (gWorld && o->mv->type >= 4) o->rcAnim = 1;
        if (o->mv->type == 4) { moveBall(o); continue; }
        if (o->mv->type != 5 || o->mv->steps.empty()) continue;
        if (o->mtSpeed == 0) {
            if (o->mtPause == 0) { o->rcSpeed = 0; continue; }
            o->mtPause -= (int)timerDelta;
            if (o->mtPause > 0) { o->rcSpeed = 0; continue; }
            o->mtPause = 0; o->mtSpeed = o->mtStopSpeed & 255; o->mtStopSpeed = 0;
        }
        o->rcSpeed = o->mtSpeed;
        double step = o->mtSpeed * 8192.0 * (timerDelta / (1000.0 / 60.0));
        o->mtCalc += step;
        int d = (int)(o->mtCalc / 65536.0);
        if (d < o->mtLen) {
            o->x = o->mtCos * d / 16384 + o->mtXO;
            o->y = d * o->mtSin / 16384 + o->mtYO;
            continue;
        }
        o->x = o->mtXD; o->y = o->mtYD;
        MoveDef* m = o->mv;
        if (o->mtBack) {
            if (o->pathStep > 0) { pathGo(o, o->pathStep - 1); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
            o->mtBack = false;   // back at the start
        } else {
            int next = o->pathStep + 1;
            if (next < (int)m->steps.size()) { pathGo(o, next); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
            if (m->mtReverse) { o->mtBack = true; pathGo(o, (int)m->steps.size() - 1); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
        }
        int next = (int)m->steps.size();
        if (m->mtRepos) { o->x = o->mtXS; o->y = o->mtYS; }
        if (m->mtLoop) { pathGo(o, 0); fireObjectTrigger((-20 << 16) | (o->type & 0xFFFF), o, 0); continue; }
        o->mtSpeed = 0; o->mtStopSpeed = 0; o->pathStep = next; o->mvStopped = true;
        fireObjectTrigger((-21 << 16) | (o->type & 0xFFFF), o, 0);
    }
}
