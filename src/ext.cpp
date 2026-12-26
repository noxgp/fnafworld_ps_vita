// FNaF3 Vita port - extensions used by the game
#include "run.hpp"
extern bool gWorld;
#include <ctime>
#include <map>
#include <cmath>
#include <cstring>

namespace gfx { void measureSized(int size, bool bold, const std::string& s, int maxW, int& w, int& h); }

// ------------------------------------------------------------ helpers
static std::string paramStr(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalStr(e.p[i]) : std::string(); }
static int paramInt(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalInt(e.p[i]) : 0; }
static double paramDbl(Run* rh, Evt& e, int i) { return i < (int)e.p.size() ? rh->evalDbl(e.p[i]) : 0.0; }
static Value paramVal(Run* rh, Evt& e, int i) { return i < (int)e.p.size() && e.p[i].hasExp ? rh->evalExpr(e.p[i].exp) : Value(0); }

// ------------------------------------------------------------ Ini (kcini)
struct IniData {
    std::string file;
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> groups;
    bool dirty = false;
    std::vector<std::pair<std::string, std::string>>* group(const std::string& g, bool create) {
        for (auto& kv : groups) if (lower(kv.first) == lower(g)) return &kv.second;
        if (!create) return nullptr;
        groups.push_back({g, {}});
        return &groups.back().second;
    }
    std::string* item(const std::string& g, const std::string& i, bool create) {
        auto* gr = group(g, create); if (!gr) return nullptr;
        for (auto& kv : *gr) if (lower(kv.first) == lower(i)) return &kv.second;
        if (!create) return nullptr;
        gr->push_back({i, ""});
        return &gr->back().second;
    }
    void load() {
        groups.clear();
        if (file.empty()) return;
        std::vector<std::string> rows;
        FILE* f = fopen(save_path(file.c_str()).c_str(), "rb");
        if (f) {
            char line[4096];
            while (fgets(line, sizeof line, f)) rows.push_back(line);
            fclose(f);
        } else {   // not saved by the player: maybe a file embedded in the game (subtitles_*.txt)
            std::string b = lower(file); size_t sl = b.find_last_of("\\/"); if (sl != std::string::npos) b = b.substr(sl + 1);
            auto it = gApp->binFiles.find(b);
            if (it == gApp->binFiles.end()) { LOG("ini: no file %s\n", file.c_str()); return; }
            LOG("ini: embedded %s (%d bytes)\n", b.c_str(), (int)it->second.size());
            std::string all(it->second.begin(), it->second.end()), cur;
            for (char ch : all) { cur += ch; if (ch == '\n') { rows.push_back(cur); cur.clear(); } }
            if (!cur.empty()) rows.push_back(cur);
        }
        std::string cur;
        for (std::string s : rows) {
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            if (s.empty()) continue;
            if (s[0] == '[') { size_t e = s.find(']'); cur = s.substr(1, e == std::string::npos ? std::string::npos : e - 1); group(cur, true); continue; }
            size_t eq = s.find('=');
            if (eq == std::string::npos) continue;
            *item(cur, s.substr(0, eq), true) = s.substr(eq + 1);
        }
    }
    void save() {
        if (!dirty || file.empty()) return;
        dirty = false;
        FILE* f = fopen(save_path(file.c_str()).c_str(), "wb");
        if (!f) { LOG("ini save failed %s\n", file.c_str()); return; }
        for (auto& g : groups) {
            fprintf(f, "[%s]\n", g.first.c_str());
            for (auto& kv : g.second) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
        }
        fclose(f);
    }
};
static std::map<std::string, IniData*> gIniFiles;   // shared by file name (like the INI cache)
static IniData* iniFor(const std::string& name) {
    std::string k = lower(name);
    auto it = gIniFiles.find(k);
    if (it != gIniFiles.end()) return it->second;
    IniData* d = new IniData(); d->file = name; d->load();
    gIniFiles[k] = d;
    return d;
}

// for the scenes the port adds: the same files the game's own Ini object uses
int iniGetInt(const std::string& file, const std::string& group, const std::string& item) {
    auto* s = iniFor(file)->item(group, item, false); return s ? atoi(s->c_str()) : 0;
}
void iniPutInt(const std::string& file, const std::string& group, const std::string& item, int v) {
    IniData* d = iniFor(file); *d->item(group, item, true) = std::to_string(v); d->dirty = true; d->save();
}

static std::string valToStr(const Value& v) {
    if (v.t == Value::STR) return *v.ps;
    if (v.t == Value::INT) return std::to_string(v.i);
    return fmt_double(v.d);
}

struct ExtIni : ExtBase {
    IniData* ini = nullptr;
    IniData mem;
    std::string curGroup, curItem;
    IniData* d() { return ini ? ini : &mem; }
    void create(Run* rh) override {
        // flags + file name in ext data (unicode)
        auto& ed = ho->def->extData;
        std::string fn;
        if (ed.size() > 2) {
            for (size_t i = 2; i + 1 < ed.size(); i += 2) { uint16_t c = ed[i] | (ed[i + 1] << 8); if (!c) break; fn += (char)c; }
        }
        if (!fn.empty()) ini = iniFor(fn);
    }
    void endLoop(Run* rh) override { if (ini) ini->save(); }
    void destroy(Run* rh) override { if (ini) ini->save(); }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: curGroup = paramStr(rh, e, 0); break;
            case 1: curItem = paramStr(rh, e, 0); break;
            case 2: { auto* s = d()->item(curGroup, curItem, true); *s = valToStr(Value(paramInt(rh, e, 0))); d()->dirty = true; break; }
            case 5: { auto* s = d()->item(curGroup, curItem, true); *s = paramStr(rh, e, 0); d()->dirty = true; break; }
            case 6: { std::string fn = paramStr(rh, e, 0); if (ini) ini->save(); ini = fn.empty() ? nullptr : iniFor(fn); break; }
            case 7: { std::string it = paramStr(rh, e, 0); Value v = paramVal(rh, e, 1); *d()->item(curGroup, it, true) = valToStr(Value(v.getInt())); d()->dirty = true; break; }
            case 8: { std::string g = paramStr(rh, e, 0), it = paramStr(rh, e, 1); Value v = paramVal(rh, e, 2); *d()->item(g, it, true) = valToStr(Value(v.getInt())); d()->dirty = true; break; }
            case 9: { std::string it = paramStr(rh, e, 0), v = paramStr(rh, e, 1); *d()->item(curGroup, it, true) = v; d()->dirty = true; break; }
            case 10: { std::string g = paramStr(rh, e, 0), it = paramStr(rh, e, 1), v = paramStr(rh, e, 2); *d()->item(g, it, true) = v; d()->dirty = true; break; }
            case 11: case 12: {
                std::string g = num == 11 ? curGroup : paramStr(rh, e, 0), it = paramStr(rh, e, num == 11 ? 0 : 1);
                auto* gr = d()->group(g, false);
                if (gr) { for (size_t i = 0; i < gr->size(); i++) if (lower((*gr)[i].first) == lower(it)) { gr->erase(gr->begin() + i); break; } }
                d()->dirty = true; break;
            }
            case 13: {
                std::string g = paramStr(rh, e, 0);
                auto& G = d()->groups;
                for (size_t i = 0; i < G.size(); i++) if (lower(G[i].first) == lower(g)) { G.erase(G.begin() + i); break; }
                d()->dirty = true; break;
            }
            default: LOG("ini action %d\n", num); break;
        }
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 0: { auto* s = d()->item(curGroup, curItem, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 1: { auto* s = d()->item(curGroup, curItem, false); return Value(s ? *s : std::string("")); }
            case 2: { std::string it = rh->nextParam().getString(); auto* s = d()->item(curGroup, it, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 3: { std::string g = rh->nextParam().getString(); std::string it = rh->nextParam().getString(); auto* s = d()->item(g, it, false); return Value(s ? atoi(s->c_str()) : 0); }
            case 4: { std::string it = rh->nextParam().getString(); auto* s = d()->item(curGroup, it, false); return Value(s ? *s : std::string("")); }
            case 5: { std::string g = rh->nextParam().getString(); std::string it = rh->nextParam().getString(); auto* s = d()->item(g, it, false); return Value(s ? *s : std::string("")); }
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Multiple Touch
struct TouchSlot { bool active = false; int fid = -1; float x = 0, y = 0, sx = 0, sy = 0; };
static TouchSlot gTouch[10];
static int gLastNew = -1, gLastEnd = -1, gTouchCount = 0, gLastTouch = -1;
static int gNewLoop = -1, gEndLoop = -1;
static int gTouchFrameLoop = -1;

static int gTouchEvent = 0;   // 1 = new, 2 = end (this call)
void touchUpdate(Run* rh) {
    gTouchEvent = 0;
    if (gTouchFrameLoop == rh->totalLoops) return;
    gTouchFrameLoop = rh->totalLoops;
    // process at most one begin and one end per loop
    auto& ts = plat::touches();
    auto& nt = plat::newTouches();
    auto& et = plat::endedTouches();
    // update positions
    for (auto& t : ts) for (auto& s : gTouch) if (s.active && s.fid == t.id) { s.x = t.x + rh->winX; s.y = t.y + rh->winY; }
    if (!et.empty()) {
        int fid = et.front(); et.erase(et.begin());
        for (int i = 0; i < 10; i++) if (gTouch[i].active && gTouch[i].fid == fid) { gTouch[i].active = false; gLastEnd = i; gEndLoop = rh->loopCount; gTouchCount--; gTouchEvent = 2; if (getenv("FNAF_TOUCHLOG")) LOG("touch end slot %d loop %d\n", i, rh->loopCount); break; }
    } else if (!nt.empty()) {
        int fid = nt.front();
        bool still = false; float x = 0, y = 0;
        auto lp = plat::lastPos.find(fid); if (lp != plat::lastPos.end()) { x = lp->second.first; y = lp->second.second; }
        for (auto& t : ts) if (t.id == fid) { still = true; x = t.x; y = t.y; }
        nt.erase(nt.begin());
        for (int i = 0; i < 10; i++) if (!gTouch[i].active) {
            gTouch[i].active = true; gTouch[i].fid = fid; gTouch[i].x = gTouch[i].sx = x + rh->winX; gTouch[i].y = gTouch[i].sy = y + rh->winY;
            gLastNew = i; gLastTouch = i; gNewLoop = rh->loopCount; gTouchCount++; gTouchEvent = 1;
            if (!still) et.push_back(fid);   // quick tap: end next loop
            if (getenv("FNAF_TOUCHLOG")) LOG("touch new slot %d fid %d at %.0f,%.0f loop %d\n", i, fid, x, y, rh->loopCount);
            break;
        }
    }
}
void touchReset() { for (auto& s : gTouch) s = TouchSlot(); gLastNew = gLastEnd = gLastTouch = -1; gTouchCount = 0; gNewLoop = gEndLoop = -1; }

struct ExtMT : ExtBase {
    void handle(Run* rh) override {
        touchUpdate(rh);
        int ev = gTouchEvent;
        if (ev == 0) { if (gNewLoop == rh->loopCount) ev = 1; else if (gEndLoop == rh->loopCount) ev = 2; }
        if (ev == 1) { rh->fireExtTrigger(ho, 0); rh->fireExtTrigger(ho, 2); rh->fireExtTrigger(ho, 6); }
        else if (ev == 2) { rh->fireExtTrigger(ho, 1); rh->fireExtTrigger(ho, 3); }
    }
    bool under(Run* rh, Obj* o, int slot) {
        if (slot < 0 || slot >= 10 || !gTouch[slot].active) return false;
        return rh->pointIn(o, (int)gTouch[slot].x, (int)gTouch[slot].y);
    }
    bool selectUnder(Run* rh, short oi, int slot) {
        if (slot < 0 || slot >= 10 || !gTouch[slot].active) return false;
        // when several instances overlap under the finger (the camera-map hitboxes do), keep only the one whose
        // centre is closest; otherwise a finger wobbling into the neighbour's hitbox cancels the camera switch
        int tx = (int)gTouch[slot].x, ty = (int)gTouch[slot].y;
        // (instances sharing the same centre all stay: the title menu stacks one touch zone per layer)
        auto dist = [&](Obj* o, long& d) {
            int x1, y1, x2, y2; rh->bbox(o, x1, y1, x2, y2);
            if (!(tx >= x1 && tx < x2 && ty >= y1 && ty < y2)) return false;
            long dx = 2 * tx - x1 - x2, dy = 2 * ty - y1 - y2; d = dx * dx + dy * dy; return true;
        };
        bool any = false; long bestD = 0;
        rh->filter(oi, false, [&](Obj* o) { long d; if (dist(o, d) && (!any || d < bestD)) { any = true; bestD = d; } return true; });
        return rh->filter(oi, false, [&](Obj* o) { long d; return dist(o, d) && d == bestD; });
    }
    bool condition(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: { int id = paramInt(rh, e, 0); return (id < 0 || gLastNew == id) && gNewLoop == rh->loopCount; }
            case 1: { int id = paramInt(rh, e, 0); return (id < 0 || gLastEnd == id) && gEndLoop == rh->loopCount; }
            case 2: return gNewLoop == rh->loopCount;
            case 3: return gEndLoop == rh->loopCount;
            case 5: { int id = paramInt(rh, e, 0); return id >= 0 && id < 10 && gTouch[id].active; }
            case 6: { if (gNewLoop != rh->loopCount) return false; return selectUnder(rh, e.p[0].oi, gLastNew); }
            case 7: { int id = paramInt(rh, e, 0); return selectUnder(rh, e.p[1].oi, id); }
            case 9: return false;
        }
        return false;
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 0: return Value(gTouchCount);
            case 1: return Value(gLastTouch);
            case 2: case 3: case 6: case 7: case 8: case 9: {
                int id = rh->nextParam().getInt();
                if (id < 0 || id >= 10) return Value(-1);
                TouchSlot& s = gTouch[id];
                if (num == 2) return Value((int)lroundf(s.x));
                if (num == 3) return Value((int)lroundf(s.y));
                if (num == 6) return Value((int)lroundf(s.sx));
                if (num == 7) return Value((int)lroundf(s.sy));
                if (num == 8) return Value((int)lroundf(s.x - s.sx));
                return Value((int)lroundf(s.y - s.sy));
            }
            case 4: return Value(gLastNew);
            case 5: return Value(gLastEnd);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ KYSO image sequence player
struct ExtKyso : ExtBase {
    std::vector<int> imgs;
    int mode = 0, flags = 0, speed = 0, backTo = 0;
    int counter = 0, inFrame = 0, frame = 0, repeat = 1;
    bool play = false, loop = false, endedNow = false;
    int endLoop_ = -1;
    void create(Run* rh) override {
        auto& d = ho->def->extData;
        Reader r(d.data(), d.size(), 0);
        if (d.size() < 20) return;
        int w = r.s16(), h = r.s16(); (void)w; (void)h;
        mode = r.s32(); flags = r.s32(); r.skip(4); speed = r.s32();
        if (ho->def->extVersion == 2) { backTo = r.s16(); r.s16(); }
        int n = r.s16();
        for (int i = 0; i < n && r.p + 2 <= d.size(); i++) imgs.push_back(r.s16());
        loop = (flags & 2) != 0; play = (flags & 1) != 0;
        if (!imgs.empty()) ho->setImage(imgs[0]);
        ho->rcSpeed = speed;
    }
    bool animStep(Run* rh) {
        int c = counter + speed;
        int f = inFrame;
        while (c > 100) {
            c -= 100; f++;
            if (f >= (int)imgs.size()) {
                f = backTo > 0 ? backTo - 1 : 0;
                if (repeat != 0) {
                    repeat--;
                    if (repeat == 0) {
                        frame = (int)imgs.size() - 1;
                        ho->setImage(imgs[frame]);
                        counter = c;
                        endLoop_ = rh->loopCount;
                        if (!loop) inFrame = f;
                        rh->fireExtTrigger(ho, 2);
                        return true;
                    }
                }
            }
        }
        if (f < 0) f = 0;
        counter = c;
        if (f < (int)imgs.size()) ho->setImage(imgs[f]);
        inFrame = f; frame = f;
        return false;
    }
    void handle(Run* rh) override {
        if (imgs.empty()) return;
        if (loop) repeat = 2;
        if (play && repeat > 0) {
            if (animStep(rh) && repeat == 0 && !loop) play = false;
        }
    }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: mode = paramInt(rh, e, 0); break;
            case 1: repeat = 1; counter = 0; inFrame = 0; play = true; break;
            case 2: repeat = 1; counter = 0; inFrame = 0; play = true; loop = true; break;
            case 3: repeat = 0; counter = 0; inFrame = 0; frame = 0; if (!imgs.empty()) ho->setImage(imgs[0]); play = false; loop = false; break;
            case 4: speed = std::max(0, std::min(100, paramInt(rh, e, 0))); break;
            case 5: break;   // preload custom: textures stream on demand
            case 6: { float s = (float)paramDbl(rh, e, 0); ho->scaleX = ho->scaleY = s; break; }
            case 7: ho->scaleX = (float)paramDbl(rh, e, 0); break;
            case 8: ho->scaleY = (float)paramDbl(rh, e, 0); break;
            case 9: ho->angle = (float)paramDbl(rh, e, 0); break;
            case 10: backTo = paramInt(rh, e, 0); break;
        }
    }
    bool condition(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 1: return true;   // all loaded
            case 2: return endLoop_ == rh->loopCount;
            case 3: return play;
            case 4: return play;
        }
        return false;
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            case 1: return Value((int)imgs.size());
            case 2: return Value(frame);
            case 3: return Value((double)ho->scaleX);
            case 4: return Value((double)ho->scaleY);
            case 5: return Value((double)ho->angle);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Calculate text rect
struct ExtCalcRect : ExtBase {
    int size = 12; bool bold = false; std::string text; int maxW = 10000; int w = 0, h = 0;
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: paramStr(rh, e, 0); size = paramInt(rh, e, 1); bold = paramInt(rh, e, 2) != 0; break;
            case 1: text = paramStr(rh, e, 0); break;
            case 2: maxW = paramInt(rh, e, 0); break;
            case 3: gfx::measureSized(size, bold, text, maxW, w, h); break;
        }
    }
    Value expression(Run* rh, int num) override { return Value(num == 0 ? w : h); }
};

// ------------------------------------------------------------ Date & Time
int uiFontOf(int size, bool bold);   // plat_sdl.cpp
struct ExtClock : ExtBase {
    bool stopwatch = false, running = false; int64_t ms = 0;   // Rainbow Adventure's timer
    void create(Run* rh) override { stopwatch = gWorld && rh->frameIndex == 41; }
    void handle(Run* rh) override { if (running) ms += rh->timerDelta; }
    void action(Run* rh, int num, Evt& e) override { if (num == 8) ms = 0; else if (num == 9) running = true; else if (num == 10) running = false; }
    bool draws() override { return stopwatch; }
    void draw(Run* rh) override {
        char b[24]; int s = (int)(ms / 1000); snprintf(b, sizeof b, "%02d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        bool in = ho->def->oeFlags & 2048;
        gfx::text(uiFontOf(18, false), b, ho->x - (in ? 0 : rh->winX), ho->y - (in ? 0 : rh->winY), 128, 64, 0xFFFFFF, 1 | 4, 255);
    }
    Value expression(Run* rh, int num) override {
        time_t t = time(nullptr); struct tm* lt = localtime(&t);
        switch (num) {
            case 0: return Value(lt->tm_sec);
            case 1: return Value(lt->tm_min);
            case 2: return Value(lt->tm_hour);
            case 3: return Value(lt->tm_wday);
            case 5: return Value(lt->tm_mday);
            case 6: return Value(lt->tm_mon + 1);
            case 7: return Value(lt->tm_year + 1900);
        }
        return Value(0);
    }
};

// ------------------------------------------------------------ Layer object
struct ExtLayer : ExtBase {
    void action(Run* rh, int num, Evt& e) override {
        if (num == 31 || num == 32) {
            int l = paramInt(rh, e, 0) - 1;
            if (l >= 0 && l < (int)rh->layerVisible.size()) rh->layerVisible[l] = (num == 31);
        }
    }
};

// ------------------------------------------------------------ AndroidPlus / Android / misc
struct ExtAndroidPlus : ExtBase {
    void action(Run* rh, int num, Evt& e) override {
        if (num == 1) { int m = paramInt(rh, e, 0); gfx::setLetterbox(m == 2 || m == 3); }   // set view mode: 5 stretch, 2 keep aspect
    }
    Value expression(Run* rh, int num) override {
        switch (num) {
            // the Vita's screen: 5 inch, 960x544 at ~220 dpi
            case 3: return Value(5.0);
            case 4: return Value(960.0 / 220.0);      // physical width in inches (sizes the touch joystick)
            case 5: return Value(544.0 / 220.0);
            case 6: case 7: case 8: return Value(220.0);
            // view size in pixels: 960x544, or 725x544 in 4:3 mode (the game sizes the touch joystick and
            // its buttons from this aspect ratio)
            case 37: { int w, h; gfx::viewSize(w, h); return Value(w); }
            case 38: { int w, h; gfx::viewSize(w, h); return Value(h); }
        }
        return Value(0);
    }
    bool condition(Run* rh, int num, Evt& e) override { return false; }
};
struct ExtAndroid : ExtBase {
    void action(Run* rh, int num, Evt& e) override {
        if (num == 12) plat::vibrate(paramInt(rh, e, 0));
    }
};
struct ExtPerspective : ExtBase {
    int zoom = 150, effect = 0, dir = 0, pw = 0, ph = 0;
    // position-transform slots (AddCoordinates / ApplyTo): place objects drawn above the warp so they follow it
    struct Slot { int x, y, l, t, r, b; double sx, sy; };
    std::map<int, Slot> slots;
    void create(Run* rh) override {
        auto& d = ho->def->extData;
        short w = 0, h = 0;
        if (d.size() >= 8) { memcpy(&w, d.data() + 4, 2); memcpy(&h, d.data() + 6, 2); }
        if (d.size() >= 10) { effect = d[8]; dir = d[9] ? 1 : 0; }
        if (d.size() >= 16) { int z; memcpy(&z, d.data() + 12, 4); zoom = z; }
        pw = w > 0 ? w : rh->app->w; ph = h > 0 ? h : rh->app->h;
    }
    void applyTo(Run* rh, Obj* o, const Slot& s, int mode) {
        double scx = 1, scy = 1; int px = s.x, py = s.y;
        bool on = ho->visible && ho->shown && (ho->layer >= (int)rh->layerVisible.size() || rh->layerVisible[ho->layer]);
        if (on && effect == 0 && dir == 0) {
            double W = pw, H = ph, Z = zoom, k = W / 3.1415;
            // the warp object is scrolling-independent: it always covers the screen, so work from its frame position
            bool indep = (ho->def->oeFlags & 2048) != 0;
            double hx = ho->x + (indep ? rh->winX : 0), hy = ho->y + (indep ? rh->winY : 0);
            auto f = [&](double xx) { return H / std::max(1.0, sin((float)((xx - hx - W / 2) / k + 1.57075)) * Z + H - Z); };
            double a = f(s.l), b = f(s.r);
            scy = mode == 0 ? std::min(a, b) : mode == 1 ? std::max(a, b) : mode == 2 ? (a + b) / 2 : 1.0;
            py = (int)hy + (int)(f(s.x) * ((s.y - hy) - H / 2)) + (int)(H / 2);
        }
        o->x = px; o->y = py;
        o->scaleX = (float)(scx * s.sx); o->scaleY = (float)(scy * s.sy);
    }
    void action(Run* rh, int num, Evt& e) override {
        switch (num) {
            case 0: zoom = paramInt(rh, e, 0); break;   // set zoom value
            case 22: {   // add coordinates to slot
                Slot s; int id = paramInt(rh, e, 0);
                s.x = paramInt(rh, e, 1); s.y = paramInt(rh, e, 2); s.l = paramInt(rh, e, 3); s.t = paramInt(rh, e, 4);
                s.r = paramInt(rh, e, 5); s.b = paramInt(rh, e, 6); s.sx = paramDbl(rh, e, 7); s.sy = paramDbl(rh, e, 8);
                slots[id] = s; break;
            }
            case 23: slots.erase(paramInt(rh, e, 0)); break;
            case 24: slots.clear(); break;
            case 26: {   // apply slot transform to object (repeats for each selected instance)
                if (e.p.size() < 3) break;
                const std::vector<OIL*>& ls = rh->oilsOf(e.p[1].oi);
                std::vector<Obj*> list;
                for (OIL* l : ls) { auto& sl = rh->selected(l); list.insert(list.end(), sl.begin(), sl.end()); }
                int saved = rh->actionLoopIdx;
                for (size_t j = 0; j < list.size(); j++) {
                    rh->actionLoopIdx = (int)j;
                    int id = paramInt(rh, e, 0), mode = paramInt(rh, e, 2);
                    auto it = slots.find(id);
                    if (it != slots.end() && !list[j]->dead) applyTo(rh, list[j], it->second, mode);
                }
                rh->actionLoopIdx = saved;
                break;
            }
        }
    }
    Value expression(Run* rh, int num) override { return Value(zoom); }
};
struct ExtNull : ExtBase {};

ExtBase* create_extension(Run* rh, Obj* o) {
    if (getenv("FNAF_EXTDBG")) LOG("create ext type %d name %s (%d names)\n", o->type, gApp->extNames.count(o->type) ? gApp->extNames[o->type].c_str() : "?", (int)gApp->extNames.size());
    auto en = gApp->extNames.find(o->type);   // by name when the game lists its extensions (type numbers differ per game)
    if (en != gApp->extNames.end()) {
        const std::string& n = en->second;
        if (n == "kcini") return new ExtIni();
        if (n == "kcclock") return new ExtClock();
    }
    switch (o->type) {
        case 33: return new ExtIni();
        case 42: return new ExtMT();
        case 44: return new ExtKyso();
        case 37: return new ExtCalcRect();
        case 34: return new ExtClock();
        case 43: return new ExtLayer();
        case 40: return new ExtAndroidPlus();
        case 35: return new ExtAndroid();
        case 32: return new ExtPerspective();
        default: return new ExtNull();
    }
}

static std::set<std::string> gSeen;
static void noteExt(Obj* o, const char* k, int num) {
    if (!getenv("FNAF_EXTLOG")) return;
    char b[128]; snprintf(b, sizeof b, "%s type=%d %s %d", o->def->name.c_str(), o->type, k, num);
    if (gSeen.insert(b).second) LOG("EXTUSE %s\n", b);
}
bool extCondition(Run* rh, Obj* o, int num, Evt& e) { noteExt(o, "cond", num); return o->ext->condition(rh, num, e); }
void extAction(Run* rh, Obj* o, int num, Evt& e) { noteExt(o, "act", num); o->ext->action(rh, num, e); }
Value extExpression(Run* rh, Obj* o, int num) { if (!o->ext) return Value(0); noteExt(o, "exp", num); return o->ext->expression(rh, num); }
