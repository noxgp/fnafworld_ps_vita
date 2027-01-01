// FNaF3 Vita port - runtime structures (Clickteam Fusion subset)
#pragma once
#include <cstdlib>
// debug switches: read once per call site (getenv is slow in hot loops on the Vita)
#define ENVC(n) ([]() -> const char* { static const char* v_ = getenv(n); return v_; }())
#include "ccn.hpp"
#include "plat.hpp"
#include <set>

struct Obj;
extern bool gBattleOn, gHoldVictory;   // state the added conditions -900 / -901 look at
struct Run;
struct OIL;

// ------------------------------------------------------------ extensions
struct ExtBase {
    Obj* ho = nullptr;
    virtual ~ExtBase() {}
    virtual void create(Run* rh) {}
    virtual void handle(Run* rh) {}
    virtual void endLoop(Run* rh) {}
    virtual void destroy(Run* rh) {}
    virtual bool condition(Run* rh, int num, Evt& e) { return false; }
    virtual void action(Run* rh, int num, Evt& e) {}
    virtual Value expression(Run* rh, int num) { return Value(0); }
    virtual bool draws() { return false; }
    virtual void draw(Run* rh) {}
};
ExtBase* create_extension(Run* rh, Obj* o);

// ------------------------------------------------------------ objects
struct Obj {
    // what every logic step reads for every object comes first, close together (the Vita's cache lines are 32 bytes)
    bool visible = true;
    bool dead = false;
    bool shown = true;          // object-level "hidden" (ACT_EXTHIDE)
    bool hasAnim = false;       // animation (CRAni port)
    int flashMs = 0, flashAcc = 0;   // flash action: toggles visibility every flashMs
    MoveDef* mv = nullptr;
    ExtBase* ext = nullptr;
    OIDef* def = nullptr;
    OIL* oil = nullptr;
    short oi = 0, type = 0;
    int number = 0;
    int x = 0, y = 0;
    int layer = 0;
    int z = 0;                  // draw order within layer
    // image
    int img = -1;
    int rcAnim = 0, rcDir = 0, raAnimOn = -1, raAnimDir = -1, raAnimNumberOfFrame = 0;
    int raAnimForced = 0, raAnimDirForced = 0, raAnimSpeedForced = 0, raAnimFrameForced = 0;
    int imgW = 0, imgH = 0, hotX = 0, hotY = 0;   // unscaled image info
    float scaleX = 1, scaleY = 1, angle = 0;
    int ink = 0, inkParam = 0;
    int blend = 0;              // 0 opaque .. 255 invisible ("alpha coefficient")
    int effect = 0;             // shader effect index (unused visually)
    int rcSpeed = 0, rcMinSpeed = 0, rcMaxSpeed = 100;
    int raAnimFrame = 0, raAnimCounter = 0;
    int raAnimDelta = 0, raAnimDeltaSpeed = 0, raAnimSpeed = -1, raAnimMinSpeed = -1, raAnimMaxSpeed = -1;
    int raAnimRepeat = 0, raAnimRepeatLoop = 0;
    int raAnimPreviousDir = -1;
    bool raAnimStopped = false;
    Anim* raAnimOffset = nullptr;
    AnimDir* raAnimDirOffset = nullptr;
    AnimDir* streamDir = nullptr; AnimDir* drawnDir = nullptr; int drawnImg = -1, lateFrames = 0, drawnLoop = -10; int64_t bornT = 0;   // background loading: direction already asked for, picture shown last
    // alterable values
    std::vector<Value> values;
    std::vector<std::string> strings;
    uint32_t flags = 0;
    // counter
    Value cval;
    std::map<const void*, int> hitStamp;   // collision conditions: last tick this object was touching
    int cmin = 0, cmax = 0;
    // text / string
    int textCur = 0;
    std::string text;
    int textColor = 0xFFFFFF, textFont = 0, textFlags = 0;
    int boxW = 0, boxH = 0;
    // movement (path)
    int mvType = 0; bool mvStopped = true; int mvSpeed = 0;
    int ballSpeed = 0, ballStop = 0; double ballFX = 0, ballFY = 0;   // bouncing-ball movement
    bool mtBack = false;   // path: travelling back (reverse at end)
    int pathStep = 0; double pathPos = 0; int pathPause = 0; double fx = 0, fy = 0;
    int mtSpeed = 0, mtStopSpeed = 0, mtPause = 0, mtLen = 0, mtCos = 0, mtSin = 0, mtXO = 0, mtYO = 0, mtXD = 0, mtYD = 0, mtXS = 0, mtYS = 0; double mtCalc = 0;
    // runtime
    int createdLoop = 0;
    int forEachIndex = 0;
    int64_t ghostAt = 0;
    void setImage(int h);
};

struct OIL {
    std::vector<Obj*> objs;      // live objects in creation order
    int selStamp = -1;
    short oi = 0;
    std::vector<Obj*> sel;       // current selection
    OIDef* def = nullptr;
    std::vector<Obj*> saved;     // child event save
    std::vector<OIL*> self;      // just this one: what oilsOf() gives for a plain object
};

// The conditions an event starts with, as far as they are plain tests without side effects, packed together. Most of
// FNaF World's 2200 map and battle events fail right here, without touching the event itself.
struct QuickCond {
    enum K : uint8_t { VAR, COUNTER, ANIM, ANIMEND, HIDDEN, SHOWN, NUMBER, STOPPED, CLICK, LOOP, ONCE, NEVER } k; bool neg; short cmp; short idx; int v;
    OIL* l; const std::vector<OIL*>* ls;   // one list, or the lists of a qualifier
};

struct Trigger {   // list of group indices whose first condition matches
    std::vector<int> groups;
};

struct TimerEvt { std::string name; int64_t at; int loops; int every; };

// ------------------------------------------------------------ runtime
struct Run {
    App* app = nullptr;
    FrameDef* fr = nullptr;
    int frameIndex = 0, nextFrame = -1;
    bool quit = false;
    bool restartFrame = false;
    int64_t timer = 0;          // ms since frame start
    int64_t timerDelta = 16;
    int loopCount = 0;
    int totalLoops = 0;
    int evtCount = 0;           // event stamp for selections
    std::vector<OIL*> touched;  // object lists the present event has selected in (stamp = evtCount)
    void newEvent() { evtCount++; touched.clear(); }
    void stamp(OIL* l) { if (l->selStamp != evtCount) { l->selStamp = evtCount; touched.push_back(l); } }
    std::map<short, std::vector<OIL*>> qualOils;   // qualifier -> object lists
    std::vector<Obj*> extObjs;  // objects with an extension, creation order
    std::vector<std::vector<Obj*>> keepPool; size_t keepDepth = 0;   // scratch lists of filter(), kept to avoid allocating
    uint32_t rndSeed = 12345;
    std::vector<Value> gvals;
    std::vector<std::string> gstrs;
    std::vector<Obj*> objects;  // all live objects (creation order)
    std::map<short, OIL*> oils;
    std::vector<OIL*> oilFast;   // oils by handle, for the hot lookup
    std::vector<OIL*> oilList;
    int nextNumber = 1;
    // group handling
    struct GroupInfo { int start = -1, end = -1, parent = -1; bool active = true; };
    std::map<int, GroupInfo> grp;
    std::vector<int> topList;
    std::map<int, std::vector<int>> childLists;   // parent group index -> children
    std::vector<int> groupOwner;                  // group index -> gid containing it (-1)
    // triggers
    std::map<int, std::vector<int>> loopTriggers; // fastloop id -> groups
    std::vector<int> startTriggers, endTriggers;
    std::map<int, std::vector<int>> codeTriggers; // first cond code -> groups (top level)
    // event state
    Group* curGroup = nullptr;
    int curGroupIndex = -1;
    bool actionOn = false;
    int actionLoopIdx = 0;
    Obj* actObj = nullptr; OIL* actOil = nullptr;
    int curLoopId = -1; int curLoopIndex = 0; bool loopStop = false;
    std::map<int, int> loopIndex;
    std::map<int, bool> loopStopped;
    int trigParam0 = 0, trigParam1 = 0; std::string trigString;
    Obj* trigObj = nullptr; Obj* trig2ndObj = nullptr;
    int curTrigger = 0;          // code of trigger being processed (0 = main loop)
    bool childPending = false; Param* childParam = nullptr;
    std::vector<std::map<OIL*, std::vector<Obj*>>> childStack;
    std::vector<TimerEvt> timerEvents;
    std::vector<Obj*> destroyQueue;
    // expression evaluation
    const std::vector<Tok>* toks = nullptr;
    size_t tk = 0;
    // input
    int mouseX = 0, mouseY = 0;
    bool mouseDown = false;
    int clickBtn = -1, clickCount = 0;   // click this loop
    bool keys[256] = {0};
    bool keysPressed[256] = {0};
    // foreach
    std::map<int, std::vector<Obj*>> forEachLists;
    std::map<int, Obj*> forEachCur;
    // misc
    std::vector<bool> layerVisible;
    bool layerOn(const Obj* o) const { return o->layer < 0 || o->layer >= (int)layerVisible.size() || layerVisible[o->layer]; }
    int64_t ghostT(const Obj* o) const { return timer - o->ghostAt; }
    int displayW = 960, displayH = 544;

    // --- api
    bool init(App* a);
    void startFrame(int index);
    void endFrame();
    bool step();                 // one game loop; returns false to quit
    void draw();
    // objects
    OIL* getOil(short oi);
    const std::vector<short>& named(const std::string& name);   // handles of the objects called so
    const std::vector<OIL*>& oilsOf(short oi);   // the object's list, or those of all objects with the qualifier
    Obj* createObject(short oi, int x, int y, int layer, short hfii);
    std::vector<int> fireGroups;   // Freddy in Space: the events that fire the gun
    void fireGun();
    void destroyObject(Obj* o);
    void flushDestroyed();
    // Fusion counts positions in the frame, also for an object that stays on the screen while the picture scrolls
    // ("follow the frame" off). Its x, y here are screen positions, so these are what has to be added.
    int offX(const Obj* o) const; int offY(const Obj* o) const;
    std::vector<Obj*> ghosts;   // destroyed objects with a "fade out" transition: only drawn, until it ends
    int  random(int n);
    // selection
    std::vector<Obj*>& selected(OIL* l);
    void selectAllOf(short oi);
    int  selCount(short oi);
    Obj* firstSelected(short oi);
    Obj* exprObject(short oi);
    void setSelection(short oi, const std::vector<Obj*>& v);
    template<class F> bool filter(short oi, bool neg, F pred);
    template<class F> bool pick(short oi, bool neg, F pred);     // same, for a test that evaluates no expression
    void setGlobalCounter(const char* name, int v);
    static bool constant(const Param& p, int& v);                // the parameter is a plain number
    // events
    std::vector<QuickCond> quick; std::vector<int> quickAt;   // quickAt[group] .. quickAt[group + 1]
    void buildQuick();
    bool quickFails(int gi) const;
    void runList(const std::vector<int>& list);
    bool evalGroup(int gi);
    void callActions(int gi);
    void execAction(Evt& a);
    bool evalCond(Evt& c, bool first);
    void runTrigger(const std::vector<int>& groups);
    void fireObjectTrigger(int code, Obj* o, int param0);
    void fireExtTrigger(Obj* o, int num);
    void startLoop(int id, int count);
    void activateGroup(int gid, bool on);
    void recomputeGroup(int gid);
    // expression
    Value evalExpr(const Expr& e);
    int evalInt(Param& p);
    double evalDbl(Param& p);
    std::string evalStr(Param& p);
    Value getExpression();
    Value evalToken();
    Value nextParam();          // for function-like tokens (ext expressions)
    // object helpers
    void updateAnim(Obj* o, bool advance);
    void animate(Obj* o);
    bool collide(Obj* a, Obj* b);
    bool pointIn(Obj* o, int px, int py);
    void bbox(Obj* o, int& x1, int& y1, int& x2, int& y2);
    void bboxRaw(Obj* o, int& x1, int& y1, int& x2, int& y2);
    int  objWidth(Obj* o);
    int  objHeight(Obj* o);
    void moveObjects();
    void moveBall(Obj* o);
    void setCounters(const std::string& list);   // test helper
    void selectMove(Obj* o, int idx);   // FNaF World: switch an object to another of its movements
    void pathGo(Obj* o, int i);
    void pathStop(Obj* o);
    void pathStart(Obj* o);
    // value helpers
    Value* objValue(Obj* o, int idx);
    std::string* objString(Obj* o, int idx);
    void setCounter(Obj* o, const Value& v);
    void resortZ();
    int zCounter = 0;
    int winX = 0, winY = 0;
    struct Bkd { int x, y, w, h, img, layer, obstacle, type; int color; short oi; bool tile = false; int alpha = 255; bool add = false; int colMode = 0; };
    std::vector<Bkd> backdrops;
    std::vector<std::pair<int, std::vector<Obj*>>> forEachPending;
    void runForEach(int id, std::vector<Obj*>& list);
    struct GlobSave { std::vector<Value> values; std::vector<std::string> strings; uint32_t flags; Value cval; std::string text; };
    std::map<short, std::vector<GlobSave>> globals;
    std::map<short, size_t> globalsUsed;
    void saveGlobals();
    void collectFrameImages(std::vector<int>& out);
    void collectFrameImagesOf(FrameDef& f, std::vector<int>& out);
};
Value vAddPub(const Value& a, const Value& b);
Value vSubPub(const Value& a, const Value& b);
extern Run* gRun;

template<class F> bool Run::filter(short oi, bool neg, F pred) {
    const std::vector<OIL*>& ls = oilsOf(oi);
    int total = 0;
    for (OIL* l : ls) {
        selected(l);
        if (keepPool.size() <= keepDepth) keepPool.resize(keepDepth + 1);
        std::vector<Obj*> keep; keep.swap(keepPool[keepDepth++]); keep.clear();
        for (size_t k = 0; k < l->sel.size(); k++) { Obj* o = l->sel[k]; if ((bool)pred(o) != neg) keep.push_back(o); }
        l->sel.swap(keep);
        keep.swap(keepPool[--keepDepth]);
        total += (int)l->sel.size();
    }
    return total > 0;
}
template<class F> bool Run::pick(short oi, bool neg, F pred) {
    const std::vector<OIL*>& ls = oilsOf(oi);
    size_t total = 0;
    for (OIL* l : ls) {
        auto& s = l->sel;
        if (l->selStamp != evtCount) {
            stamp(l); s.clear();
            for (Obj* o : l->objs) if (!o->dead && (bool)pred(o) != neg) s.push_back(o);
        } else {
            size_t w = 0;
            for (size_t k = 0; k < s.size(); k++) if ((bool)pred(s[k]) != neg) s[w++] = s[k];
            s.resize(w);
        }
        total += s.size();
    }
    return total > 0;
}
inline bool Run::constant(const Param& p, int& v) {
    if (!p.hasExp) { v = p.code == 10 || p.code == 11 || p.code == 3 || p.code == 50 ? p.s1 : p.i1; return true; }
    return p.exp.constInt(v);
}
