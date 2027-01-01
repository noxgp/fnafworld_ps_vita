// FNaF3 Vita port - event engine: conditions, actions, main loop, drawing
#include "run.hpp"

extern bool gWorld;
namespace plat { int gPadArrows = 0; }
// D-pad / stick in FNaF World's map: the arrow counts as "held" without moving the finger, so two can be held (diagonals)
bool gBattleOn = true, gHoldVictory = false;
static bool padArrow(const std::string& n) {
    const int m = plat::gPadArrows;
    return ((m & 1) && n == "button up") || ((m & 2) && n == "button down") || ((m & 4) && n == "button left") || ((m & 8) && n == "button right") || ((m & 16) && n == "map button") ||
        ((m & 32) && n == "Active 6") || ((m & 64) && n == "Active 5");
}
#define CODE(lo, hi) ((int)(((uint32_t)(uint16_t)(short)(hi) << 16) | (uint16_t)(short)(lo)))

// ------------------------------------------------------------ selection save/restore
struct SelSave {
    int evt; std::vector<std::pair<OIL*, std::vector<Obj*>>> v;
    bool actionOn; Obj* actObj; OIL* actOil; int loopIdx; Group* g; int gi;
};
static SelSave saveSel(Run* rh) {
    SelSave s; s.evt = rh->evtCount;
    for (OIL* l : rh->touched) if (l->selStamp == rh->evtCount) s.v.push_back({l, l->sel});
    s.actionOn = rh->actionOn; s.actObj = rh->actObj; s.actOil = rh->actOil; s.loopIdx = rh->actionLoopIdx;
    s.g = rh->curGroup; s.gi = rh->curGroupIndex;
    return s;
}
static void restoreSel(Run* rh, SelSave& s) {
    rh->newEvent();
    for (auto& kv : s.v) { kv.first->sel.swap(kv.second); rh->stamp(kv.first); }
    // OILs not saved: they were "untouched": leave stamp old => all objects
    rh->actionOn = s.actionOn; rh->actObj = s.actObj; rh->actOil = s.actOil; rh->actionLoopIdx = s.loopIdx;
    rh->curGroup = s.g; rh->curGroupIndex = s.gi;
}

// ------------------------------------------------------------ position param
// where the picture's action point is, from the object's own position (the muzzle of a gun)
static void actionPoint(Obj* o, int& dx, int& dy) {
    dx = dy = 0; const ImgInfo* ii = o->img >= 0 ? gfx::info(o->img) : nullptr; if (!ii) return;
    dx = (int)lround((ii->ax - ii->hx) * o->scaleX); dy = (int)lround((ii->ay - ii->hy) * o->scaleY);
}
// one of the directions of a 32-bit direction mask
static int maskDir(Run* rh, int mask) {
    std::vector<int> v; for (int k = 0; k < 32; k++) if ((uint32_t)mask >> k & 1) v.push_back(k);
    return v.empty() ? 0 : v.size() == 1 ? v[0] : v[rh->random((int)v.size())];
}
// Moving an object that follows a path takes the path along with it (CMovePath.setXPosition), otherwise the next step
// puts the object back where the path was
static void placeObj(Obj* o, int x, int y) {
    if (gWorld && o->mv && o->mv->type == 5) {
        int dx = x - o->x, dy = y - o->y;
        o->mtXO += dx; o->mtXD += dx; o->mtXS += dx; o->mtYO += dy; o->mtYD += dy; o->mtYS += dy;
    }
    o->x = x; o->y = y;
}
static bool readPosition(Run* rh, Param& p, int& x, int& y, int& layer, int& dir) {
    x = p.posX; y = p.posY; layer = p.posLayer; dir = p.posDir;
    if (p.posParent != -1) {
        Obj* par = rh->exprObject(p.posParent);
        if (!par) return false;
        x += par->x + rh->offX(par); y += par->y + rh->offY(par);
        if (layer == -1 || true) layer = par->layer;
        if (p.posFlags & 2) {
            dir = par->rcDir;
            if (gWorld) { int ax, ay; actionPoint(par, ax, ay); x += ax; y += ay; }
        }
    }
    if (layer < 0) layer = 0;
    return true;
}

// ------------------------------------------------------------ conditions
bool extCondition(Run* rh, Obj* o, int num, Evt& e);   // ext.cpp
Value sysExpression(Run* rh, const Tok& t, bool& handled) {
    short lo = (short)(t.code & 0xFFFF), hi = (short)(t.code >> 16);
    handled = true;
    switch (lo) {
        case -6:
            if (hi == 0) return Value(rh->mouseX);
            if (hi == 1) return Value(rh->mouseY);
            break;
        case -4:
            if (hi == 0) return Value((int)rh->timer);
            if (hi == 1) return Value((int)(rh->timer / 1000) % 60);
            break;
        case -3:
            if (hi == 2) return Value(rh->fr ? rh->winX : 0);
            if (hi == 3) return Value(rh->winX + rh->app->w);
            if (hi == 4) return Value(rh->winY);
            if (hi == 5) return Value(rh->winY + rh->app->h);
            if (hi == 8) return Value(rh->frameIndex + 1);
            if (hi == 0) return Value(rh->frameIndex + 1);
            break;
        case -2:
            if (hi == 7) { Value c = rh->nextParam(); return Value(snd::channelPos(c.getInt() - 1)); }
            if (hi == 2) { return Value(100); }
            break;
        default: break;
    }
    handled = false;
    return Value(0);
}

static int keyFromParam(Param& p) { return p.s1 & 0xFF; }

static bool evalMultiVar(Run* rh, Obj* o, Param& p, bool allowGlobal) {
    if (p.mvMasks != 0 && ((int)o->flags & p.mvMasks) != p.mvVals) return false;
    for (auto& m : p.mv) {
        Value v;
        if (m.global && allowGlobal) v = (m.index >= 0 && m.index < (int)rh->gvals.size()) ? rh->gvals[m.index] : Value(0);
        else { Value* pv = rh->objValue(o, m.index); if (!pv) return false; v = *pv; }
        Value w = m.dbl ? Value(m.dv) : Value(m.iv);
        if (!compareValues(v, w, m.op)) return false;
    }
    return true;
}

bool Run::evalCond(Evt& c, bool first) {
    int code = c.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    bool neg = c.neg();
    auto R = [&](bool b) { return b != neg; };
    if (lo < 0) {
        switch (code) {
            case CODE(-1, -900): return gBattleOn;      // added by the port (portFixes): the fight is not won yet
            case CODE(-1, -901): return !gHoldVictory;  // ...and the last attack is over
            case CODE(-1, -1): return R(true);
            case CODE(-1, -2): case CODE(-1, -42): return R(false);
            case CODE(-1, -3): {   // compare two general values
                Value a = evalExpr(c.p[0].exp), b = evalExpr(c.p[1].exp);
                return R(compareValues(a, b, c.p[1].exp.cmp));
            }
            case CODE(-1, -6): {  // once
                if (curGroup->flags & 1) return false;
                curGroup->flags |= 1; return true;
            }
            case CODE(-1, -7): {  // not always
                if (curGroup->flags & 2) return true;
                curGroup->inhibit = -2; curGroup->flags |= 2; return true;
            }
            case CODE(-1, -10): case CODE(-1, -11): return false;
            case CODE(-1, -16): return R(curLoopId == c.p[0].s1);
            case CODE(-1, -40): return R((c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1) == 3);
            case CODE(-1, -43): {  // start child event: restore selection
                if (!c.p.empty() && !c.p[0].ois.empty() && !childStack.empty()) {
                    auto& m = childStack.back();
                    for (auto& kv : m) { kv.first->sel = kv.second; stamp(kv.first); if (ENVC("FNAF_CHDBG")) LOG("child restore oi=%d n=%d\n", kv.first->oi, (int)kv.second.size()); }
                }
                return R(true);
            }
            case CODE(-1, -28): case CODE(-1, -29): case CODE(-1, -30): case CODE(-1, -31): case CODE(-1, -32): case CODE(-1, -33):
            case CODE(-1, -34): case CODE(-1, -35): case CODE(-1, -36): case CODE(-1, -37): case CODE(-1, -38): case CODE(-1, -39): {
                int idx = c.p[0].s1;
                Value gv = idx >= 0 && idx < (int)gvals.size() ? gvals[idx] : Value(0);
                Value v = evalExpr(c.p[1].exp);
                int k = -hi - 28; int cmp = k % 6;   // EQ NE LE LT GE GT
                static const int map[6] = {0, 1, 2, 3, 4, 5};
                return R(compareValues(gv, v, map[cmp]));
            }
            case CODE(-1, -8): {  // compare global value (generic)
                int idx = c.p[0].s1;
                Value gv = idx >= 0 && idx < (int)gvals.size() ? gvals[idx] : Value(0);
                return R(compareValues(gv, evalExpr(c.p[1].exp), c.p[1].exp.cmp));
            }
            case CODE(-2, -8): return R(!snd::channelPlaying(evalInt(c.p[0]) - 1));
            case CODE(-2, -9): return R(snd::channelPaused(evalInt(c.p[0]) - 1));
            case CODE(-3, -1): return R(first ? curTrigger == 2 : loopCount <= 2);
            case CODE(-3, -2): return R(curTrigger == 1);
            case CODE(-4, -1): {
                int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                return R(timer > t);
            }
            case CODE(-4, -7): {
                int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                Param& st = c.p[1];
                if (timer < t) return false;
                if (st.i1 == loopCount) { st.i1 = loopCount + 1; return false; }
                if (st.i2 == 1) return false;
                st.i1 = loopCount + 1; st.i2 = 1;
                return true;
            }
            case CODE(-4, -8): {   // every
                Param& st = c.p[1];
                int every = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1;
                if (st.i2 == 0) { st.i1 = every; st.i2 = -1; return false; }
                st.i1 -= (int)timerDelta;
                if (st.i1 <= 0) { st.i1 += every; return true; }
                return false;
            }
            case CODE(-4, -6): {   // on event
                std::string n = evalStr(c.p[0]);
                return curTrigger == 3 && lower(n) == lower(trigString);
            }
            case CODE(-6, -8): return R(mouseDown || (gWorld && plat::gPadArrows));   // mouse button held
            case CODE(-2, -1): { int s = c.p.empty() ? -1 : (c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1); return R(!snd::soundPlaying(s)); }   // sample not playing
            case CODE(-4, -2): { int t = c.p[0].code == 22 ? evalInt(c.p[0]) : c.p[0].i1; return R(timer < t); }
            case CODE(-6, -1): return R(keysPressed[keyFromParam(c.p[0])]);
            case CODE(-6, -2): return R(keys[keyFromParam(c.p[0])]);
            case CODE(-6, -4): {   // mouse over object
                int mx = mouseX, my = mouseY;
                const bool any = gWorld;   // FNaF World: hidden touch areas still count
                return pick(c.p[0].oi, neg, [&](Obj* o) { if (any && plat::gPadArrows && padArrow(o->def->name)) return true;
                    if (any && plat::gPadArrows && !mouseDown) return false;   // the d-pad is not a finger: the last touch (RUN...) must not count as held
                    return (any || (o->visible && o->shown && layerOn(o))) && pointIn(o, mx, my); });
            }
            case CODE(-6, -5): return R(clickCount > 0 && (c.p[0].s1 & 0xFF) == 0);
            case CODE(-6, -7): {   // click on object
                if (!(clickCount > 0 && (c.p[0].s1 & 0xFF) == 0)) return false;
                int mx = mouseX, my = mouseY;
                if (ENVC("FNAF_CLICKLOG")) { const std::vector<OIL*>& ls = oilsOf(c.p[1].oi); for (OIL* l : ls) for (Obj* q : l->objs) { int a1, b1, a2, b2; bbox(q, a1, b1, a2, b2); LOG("click %d,%d win %d,%d on %s box %d,%d-%d,%d L%d xy=%d,%d hot=%d,%d sz=%d,%d sc=%.2f oe=%x\n", mx, my, winX, winY, q->def->name.c_str(), a1, b1, a2, b2, q->layer, q->x, q->y, q->hotX, q->hotY, q->imgW, q->imgH, q->scaleX, q->def->oeFlags); } }
                const bool any = gWorld;
                { bool rr = filter(c.p[1].oi, false, [&](Obj* o) { bool pi = pointIn(o, mx, my); if (ENVC("FNAF_CLICKLOG")) LOG("  pointIn %s -> %d\n", o->def->name.c_str(), (int)pi); return (any || (o->visible && o->shown && layerOn(o))) && pi; }); if (ENVC("FNAF_CLICKLOG")) LOG("  result %d grp %d line %d\n", (int)rr, curGroupIndex, curGroup ? curGroup->line : -1); return rr; }
            }
            default: break;
        }
        LOG("unhandled condition %d/%d\n", lo, hi);
        return false;
    }
    // ---------------------------------------------------------------- object conditions
    short oi = c.oi;
    if (!c.p.empty() && c.p[0].code == 68 && hi != -34) {
        return pick(oi, false, [&](Obj* o) { return evalMultiVar(this, o, c.p[0], false); });
    }
    int k0;   // the usual case: comparing with a plain number
    switch (hi) {
        case -1:   // compare animation frame
            if (constant(c.p[0], k0)) return pick(oi, neg, [&](Obj* o) { return compareInts(o->raAnimFrame, k0, c.p[0].exp.cmp); });
            return filter(oi, neg, [&](Obj* o) { return compareInts(o->raAnimFrame, evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -2: { // animation finished
            int an = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
            if (first && curTrigger == 4) {
                if (an != trigParam0 || !trigObj) return false;
                const std::vector<OIL*>& ls = oilsOf(oi);
                if (std::find(ls.begin(), ls.end(), trigObj->oil) == ls.end()) return false;
                setSelection(oi, {trigObj});
                return true;
            }
            return pick(oi, neg, [&](Obj* o) { return an == o->raAnimOn && o->raAnimNumberOfFrame == 0; });
        }
        case -3: {
            int an = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
            return pick(oi, neg, [&](Obj* o) { return an == o->raAnimOn && o->raAnimNumberOfFrame != 0; });
        }
        case -4: { // overlapping
            short oi2 = c.p[0].oi;
            const std::vector<OIL*>& ls2 = oilsOf(oi2);
            if (!neg) {   // the usual answer is no: look before building any list
                auto of = [&](OIL* l) -> const std::vector<Obj*>& { return l->selStamp == evtCount ? l->sel : l->objs; };
                bool hit = false;
                for (OIL* l : oilsOf(oi)) { for (Obj* o : of(l)) { for (OIL* m : ls2) { for (Obj* b : of(m)) if (collide(o, b)) { hit = true; break; } if (hit) break; } if (hit) break; } if (hit) break; }
                if (!hit) return false;
            }
            size_t nOthers = 0; for (OIL* l : ls2) nOthers += selected(l).size();
            const std::vector<OIL*>& ls = oilsOf(oi);
            size_t before = 0; for (OIL* l : ls) before += selected(l).size();
            if (!before) return false;
            if (!nOthers) { if (!neg) for (OIL* l : ls) l->sel.clear(); return neg; }
            std::vector<Obj*> others; others.reserve(nOthers);
            for (OIL* l : ls2) others.insert(others.end(), l->sel.begin(), l->sel.end());
            size_t after = 0;
            std::vector<Obj*> hitOthers;
            for (OIL* l : ls) {
                auto& s = l->sel; size_t w = 0;
                for (size_t k = 0; k < s.size(); k++) {
                    Obj* o = s[k]; bool hit = false;
                    for (Obj* b : others) if (collide(o, b)) { hit = true; if (neg) break; hitOthers.push_back(b); }
                    if (hit != neg) s[w++] = o;
                }
                s.resize(w); after += w;
            }
            if (neg) return after == before;
            if (after == 0) return false;
            for (OIL* l : ls2) {
                auto& s = selected(l); size_t w = 0;
                for (size_t k = 0; k < s.size(); k++) if (std::find(hitOthers.begin(), hitOthers.end(), s[k]) != hitOthers.end()) s[w++] = s[k];
                s.resize(w);
            }
            return true;
        }
        case -7: return pick(oi, neg, [&](Obj* o) { return !o->mv || (o->mv->type == 5 ? o->mtSpeed == 0 : o->mv->type == 4 ? o->rcSpeed == 0 : o->mvStopped); });
        case -8: {  // facing direction mask
            int mask = c.p[0].hasExp ? (1 << (evalInt(c.p[0]) & 31)) : c.p[0].i1;
            return pick(oi, neg, [&](Obj* o) { return (mask >> (o->rcDir & 31)) & 1; });
        }
        case -16: if (constant(c.p[0], k0)) return pick(oi, neg, [&](Obj* o) { return compareInts(o->y + offY(o), k0, c.p[0].exp.cmp); });
            return filter(oi, neg, [&](Obj* o) { return compareInts(o->y + offY(o), evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -17: if (constant(c.p[0], k0)) return pick(oi, neg, [&](Obj* o) { return compareInts(o->x + offX(o), k0, c.p[0].exp.cmp); });
            return filter(oi, neg, [&](Obj* o) { return compareInts(o->x + offX(o), evalInt(c.p[0]), c.p[0].exp.cmp); });
        case -20: case -21: {
            if (first && curTrigger == 5 && trigObj && trigParam0 == hi) { setSelection(oi, {trigObj}); return trigObj->oi == oi; }
            if (hi == -21) return filter(oi, neg, [&](Obj* o) { return o->mv && o->mv->type == 5 && o->pathStep >= (int)o->mv->steps.size(); });
            return false;
        }
        case -22: {  // near borders
            int d = evalInt(c.p[0]);
            return pick(oi, neg, [&](Obj* o) {
                int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
                return x1 <= winX + d || x2 >= winX + app->w - d || y1 <= winY + d || y2 >= winY + app->h - d;
            });
        }
        case -23: {  // overlapping a backdrop (obstacle)
            return filter(oi, neg, [&](Obj* o) {
                int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2);
                for (auto& b : backdrops) {
                    if ((b.obstacle != 1 && b.obstacle != 2) || b.layer != o->layer) continue;
                    if (x2 <= b.x || b.x + b.w <= x1 || y2 <= b.y || b.y + b.h <= y1) continue;
                    if (b.type != 1 || b.img < 0 || b.colMode == 1) return true;
                    // fine collision against the backdrop's picture (and the object's, when it has one)
                    const bool fo = (o->type == 2) && o->img >= 0 && o->angle == 0 && o->scaleX == 1 && o->scaleY == 1;
                    int cx1 = std::max(x1, b.x), cx2 = std::min(x2, b.x + b.w), cy1 = std::max(y1, b.y), cy2 = std::min(y2, b.y + b.h);
                    for (int y = cy1; y < cy2; y++) for (int x = cx1; x < cx2; x++) {
                        if (!gfx::alphaAt(b.img, x - b.x, y - b.y)) continue;
                        if (fo && !gfx::alphaAt(o->img, x - o->x + o->hotX, y - o->y + o->hotY)) continue;
                        return true;
                    }
                }
                return false;
            });
        }
        case -24: return filter(oi, neg, [&](Obj* o) { int f = evalInt(c.p[0]); return !((o->flags >> (f & 31)) & 1); });
        case -25: return filter(oi, neg, [&](Obj* o) { int f = evalInt(c.p[0]); return (o->flags >> (f & 31)) & 1; });
        case -26: {  // compare fixed value
            int cmp = c.p[0].exp.cmp;
            return filter(oi, neg, [&](Obj* o) {
                int id = (o->number & 0xFFFF);
                return compareInts(id, evalInt(c.p[0]), cmp);
            });
        }
        case -27: case -42: case -43: case -19: case -5: case -6: case -9: case -10: case -11: case -12: case -13: case -14: case -15: case -18: case -30: case -31: case -35: case -36: case -37: case -38: case -39: case -40: case -44: case -45: case -46: case -47: case -48: case -49: {
            if (hi == -30 && c.p.size() == 2 && c.p[0].code == 19) {   // number of objects in a zone (standard Fusion)
                int n = 0; const std::vector<OIL*>& ls = oilsOf(oi);
                for (OIL* l : ls) for (Obj* o : selected(l)) if (!o->dead && o->x >= c.p[0].x1 && o->x <= c.p[0].x2 && o->y >= c.p[0].y1 && o->y <= c.p[0].y2) n++;
                return R(compareInts(n, evalInt(c.p[1]), c.p[1].exp.cmp));
            }
            if (c.p.size() < 2) {   // FNaF World uses some of these codes with their standard Fusion meaning
                if (hi == -14 && c.p.size() == 1) {   // collision = overlap
                    Evt c2 = c; c2.code = (code & 0xFFFF) | (-4 << 16);
                    bool r = evalCond(c2, first);
                    if (!r || neg || !gWorld) return r;
                    // a collision fires once, when the two first touch, not on every tick they overlap (pizza wheel)
                    return filter(oi, false, [&](Obj* o) { int& last = o->hitStamp[&c]; bool fresh = last == 0 || last < loopCount - 1; last = loopCount; return fresh; });
                }
                if (hi == -13) { Evt c2 = c; c2.code = (code & 0xFFFF) | (-23 << 16); return evalCond(c2, first); }                     // hits a backdrop
                if (hi == -12) return filter(oi, neg, [&](Obj* o) { int x1, y1, x2, y2; bbox(o, x1, y1, x2, y2); return x2 < 0 || y2 < 0 || x1 > (fr ? fr->w : app->w) || y1 > (fr ? fr->h : app->h); });
                if (hi == -15 && c.p.size() == 1) return filter(oi, neg, [&](Obj* o) { return compareInts(o->rcSpeed, evalInt(c.p[0]), c.p[0].exp.cmp); });
                break;
            }
            int cmp = c.p[1].exp.cmp, idx0;
            if ((c.p[0].hasExp ? constant(c.p[0], idx0) : (idx0 = c.p[0].s1, true)) && constant(c.p[1], k0) && c.p[1].hasExp)
                return pick(oi, neg, [&](Obj* o) {
                    if (idx0 >= 0 && idx0 < (int)o->values.size()) { const Value& v = o->values[idx0]; if (v.t == Value::INT) return compareInts(v.i, k0, cmp); }
                    Value* v = objValue(o, idx0); return v && compareValues(*v, Value(k0), cmp); });
            return filter(oi, neg, [&](Obj* o) {
                int idx = c.p[0].hasExp ? evalInt(c.p[0]) : c.p[0].s1;
                Value* v = objValue(o, idx);
                Value w = evalExpr(c.p[1].exp);
                return v && compareValues(*v, w, cmp);
            });
        }
        // an object on a hidden layer counts as hidden (the title's confirm box hides the menu layer, whose
        // Continue button sits under "No")
        case -28: return pick(oi, neg, [&](Obj* o) { return !o->visible || !o->shown || !layerOn(o); });
        case -29: return pick(oi, neg, [&](Obj* o) { return o->visible && o->shown && layerOn(o); });
        case -32: {
            int n = selCount(oi);
            return R(compareInts(n, evalInt(c.p[0]), c.p[0].exp.cmp));
        }
        case -33: {
            const std::vector<OIL*>& ls = oilsOf(oi);
            int n = 0; for (OIL* l : ls) for (Obj* o : l->objs) if (!o->dead) n++;
            return R(n == 0);
        }
        case -34: {  // pick one at random
            const std::vector<OIL*>& ls = oilsOf(oi);
            std::vector<Obj*> all;
            for (OIL* l : ls) { auto& s = selected(l); all.insert(all.end(), s.begin(), s.end()); }
            if (all.empty()) return false;
            Obj* pick = all[random((int)all.size())];
            if (!c.p.empty() && c.p[0].code == 68 && !evalMultiVar(this, pick, c.p[0], true)) return false;
            setSelection(oi, {pick});
            return true;
        }
        case -41: {  // foreach loop
            int id = c.p[0].s1;
            auto it = forEachCur.find(id);
            if (it == forEachCur.end() || !it->second) return false;
            Obj* o = it->second;
            const std::vector<OIL*>& ls = oilsOf(oi);
            if (std::find(ls.begin(), ls.end(), o->oil) == ls.end()) return false;
            setSelection(oi, {o});
            return curLoopId == -1000 - id;
        }
        default: break;
    }
    if (lo == 7 && hi == -81) {
        if (c.p[0].hasExp && constant(c.p[0], k0)) return pick(oi, neg, [&](Obj* o) { return o->cval.t == Value::INT ? compareInts(o->cval.i, k0, c.p[0].exp.cmp) : compareValues(o->cval, Value(k0), c.p[0].exp.cmp); });
        return filter(oi, neg, [&](Obj* o) { return compareValues(o->cval, evalExpr(c.p[0].exp), c.p[0].exp.cmp); });
    }
    if (lo >= 32 && hi <= -81) {
        int num = -hi - 81;
        if (first && curTrigger == 6) {
            if (!trigObj || trigParam0 != code) return false;
            const std::vector<OIL*>& ls = oilsOf(oi);
            if (std::find(ls.begin(), ls.end(), trigObj->oil) == ls.end()) return false;
            setSelection(oi, {trigObj});
            bool r = extCondition(this, trigObj, num, c);
            return r != neg;
        }
        return filter(oi, neg, [&](Obj* o) { return o->ext && extCondition(this, o, num, c); });
    }
    LOG("unhandled object condition type %d num %d\n", lo, hi);
    return false;
}

// ------------------------------------------------------------ actions
void extAction(Run* rh, Obj* o, int num, Evt& e);   // ext.cpp

static void setAnimForced(Run* rh, Obj* o, int a) { o->raAnimForced = a + 1; rh->updateAnim(o, false); }

void Run::execAction(Evt& a) {
    int code = a.code;
    short lo = (short)(code & 0xFFFF), hi = (short)(code >> 16);
    if (lo < 0) {
        switch (code) {
            case CODE(-1, 0): case CODE(-1, 44): return;
            case CODE(-1, 3): case CODE(-1, 27): case CODE(-1, 29): case CODE(-1, 28): case CODE(-1, 30): {
                int idx = a.p[0].s1;
                if (idx < 0) return;
                if (idx >= (int)gvals.size()) gvals.resize(idx + 1, Value(0));
                Value v = evalExpr(a.p[1].exp);
                if (hi == 27) v = Value(v.getInt()); else if (hi == 29) v = Value(v.getDouble());
                gvals[idx] = v; return;
            }
            case CODE(-1, 4): case CODE(-1, 31): case CODE(-1, 33): case CODE(-1, 35): case CODE(-1, 36): case CODE(-1, 37): case CODE(-1, 38): case CODE(-1, 32): case CODE(-1, 34): {
                int idx = a.p[0].s1;
                if (idx < 0) return;
                if (idx >= (int)gvals.size()) gvals.resize(idx + 1, Value(0));
                Value v = evalExpr(a.p[1].exp);
                bool add = (hi == 31 || hi == 33 || hi == 32 || hi == 34);
                gvals[idx] = add ? vAddPub(gvals[idx], v) : vSubPub(gvals[idx], v);
                return;
            }
            case CODE(-1, 6): activateGroup(a.p[0].s2, true); return;
            case CODE(-1, 7): activateGroup(a.p[0].s2, false); return;
            case CODE(-1, 14): { int id = a.p[0].s1; int n = evalInt(a.p[1]); startLoop(id, n); return; }
            case CODE(-1, 15): { int id = a.p[0].s1; loopStopped[id] = true; return; }
            case CODE(-1, 43): childPending = true; childParam = &a.p[0]; return;
            case CODE(-2, 0): { snd::play(a.p[0].s1, -1, 1, 100); return; }
            case CODE(-2, 1): if (app->name.find("World") != std::string::npos) snd::stopLoops(); else snd::stopAll(); return;
            case CODE(-2, 900): snd::play(a.p[0].s1, a.p[0].s2, 1, -1); return;   // added by the port: sound, channel
            // bit 0 of the sound's flags: uninterruptible
            case CODE(-2, 11): { int ch = evalInt(a.p[1]) - 1; snd::play(a.p[0].s1, ch, 1, -1, gWorld ? (a.p[0].s2 & 1) : -1); return; }
            case CODE(-2, 12): { int ch = evalInt(a.p[1]) - 1; int loops = evalInt(a.p[2]); snd::play(a.p[0].s1, ch, loops, -1, gWorld ? (a.p[0].s2 & 1) : -1); return; }
            case CODE(-2, 13): snd::stopChannel(evalInt(a.p[0]) - 1); return;
            case CODE(-2, 14): snd::pauseChannel(evalInt(a.p[0]) - 1, true); return;
            case CODE(-2, 15): snd::pauseChannel(evalInt(a.p[0]) - 1, false); return;
            case CODE(-2, 17): snd::setChannelVolume(evalInt(a.p[0]) - 1, evalInt(a.p[1])); return;
            case CODE(-2, 2): snd::stopSound(a.p[0].s1); return;
            case CODE(-2, 7): snd::setMainVolume(evalInt(a.p[0])); return;
            case CODE(-3, 0): nextFrame = frameIndex + 1; return;
            case CODE(-3, 1): nextFrame = std::max(0, frameIndex - 1); return;
            case CODE(-3, 2): {
                int f;
                if (a.p[0].code == 26) { int h = a.p[0].s1; f = (h >= 0 && h < (int)app->frameHandleToIndex.size()) ? app->frameHandleToIndex[h] : h; }
                else f = evalInt(a.p[0]) - 1;
                nextFrame = std::max(0, f);
                return;
            }
            case CODE(-3, 4): quit = true; return;
            case CODE(-3, 5): nextFrame = 0; return;
            case CODE(-3, 6): nextFrame = frameIndex; return;
            case CODE(-3, 7): {  // center display
                int x, y, l, d;
                if (readPosition(this, a.p[0], x, y, l, d)) {
                    winX = x - app->w / 2; winY = y - app->h / 2;
                    winX = std::max(0, std::min(winX, fr->w - app->w));
                    winY = std::max(0, std::min(winY, fr->h - app->h));
                }
                return;
            }
            case CODE(-3, 8): winX = std::max(0, std::min(evalInt(a.p[0]) - app->w / 2, fr->w - app->w)); return;
            case CODE(-3, 9): winY = std::max(0, std::min(evalInt(a.p[0]) - app->h / 2, fr->h - app->h)); return;
            case CODE(-4, 1): {
                TimerEvt t; t.name = evalStr(a.p[1]); t.at = timer + a.p[0].i1; t.loops = 1; t.every = 0;
                timerEvents.push_back(t); return;
            }
            case CODE(-5, 0): {  // create object
                Param& p = a.p[0];
                int x, y, l, d;
                if (!readPosition(this, p, x, y, l, d)) return;
                Obj* o = createObject(p.cdpOi, x, y, l, p.cdpHFII);
                if (!o) return;
                if (offX(o) || offY(o)) placeObj(o, x - offX(o), y - offY(o));
                if (o->hasAnim && (p.posFlags & 8) == 0) { o->rcDir = d & 31; }
                // like Fusion's evt_AddCurrentObject: if this event already touched the object's list (conditions
                // or an earlier action), the new instance is appended to the selection, otherwise it becomes the
                // only selected one. (FNaF 3's minigames destroy all tables, then create several and set a value
                // on all of them.)
                if (o->oil && o->oil->selStamp == evtCount) o->oil->sel.push_back(o);
                else setSelection(p.cdpOi, {o});
                return;
            }
            default: break;
        }
        LOG("unhandled action %d/%d\n", lo, hi);
        return;
    }
    // ---------------------------------------------------------------- object actions
    Obj* o = actObj;
    if (!o) return;
    switch (hi) {
        case 0: return;
        case 1: { int x, y, l, d; if (readPosition(this, a.p[0], x, y, l, d)) placeObj(o, x - offX(o), y - offY(o)); return; }
        case 2: placeObj(o, evalInt(a.p[0]) - offX(o), o->y); return;
        case 3: placeObj(o, o->x, evalInt(a.p[0]) - offY(o)); return;
        case 4:
            if (o->mv && o->mv->type == 4) { if (!o->ballStop) { o->ballStop = o->rcSpeed | 0x8000; o->rcSpeed = 0; o->ballSpeed = 0; } return; }
            if (o->mv && o->mv->type == 5) pathStop(o); o->mvStopped = true; o->rcSpeed = 0; return;
        case 5:
            if (o->mv && o->mv->type == 4) { if (o->ballStop) { o->rcSpeed = o->ballStop & 0x7FFF; o->ballSpeed = o->rcSpeed << 8; o->ballStop = 0; } return; }
            if (o->mv && o->mv->type == 5) { o->mvStopped = false; pathStart(o); } return;
        case 6: {
            int v = std::max(0, std::min(250, evalInt(a.p[0]))); o->mvSpeed = v;
            if (o->mv && o->mv->type == 4) { o->rcSpeed = v; o->ballSpeed = v << 8; o->ballStop = 0; return; }
            if (o->mv && o->mv->type == 5) { o->mtSpeed = v; o->rcSpeed = v; o->mvStopped = false; } return; }
        case 14: { int x, y, l, d; if (readPosition(this, a.p[0], x, y, l, d)) { double ang = atan2(-(double)(y - o->y - offY(o)), (double)(x - o->x - offX(o))); int dd = (int)lround(ang * 16.0 / M_PI); o->rcDir = ((dd % 32) + 32) % 32; updateAnim(o, false); } return; }
        case 15: o->raAnimStopped = true; return;
        case 16: o->raAnimStopped = false; return;
        case 17: { int an = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            if (gWorld && frameIndex == 35 && plat::crouch && an == 0 && o->def->name == "Active") an = 13;   // Freddy in Space: crouching
            if (o->hasAnim) setAnimForced(this, o, an); return; }
        case 18: if (o->hasAnim) { o->raAnimForced = 0; updateAnim(o, false); } return;
        case 19: { int sp = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; sp = std::max(0, std::min(100, sp)); o->raAnimSpeedForced = sp + 1; updateAnim(o, false); return; }
        case 20: if (o->hasAnim) { o->raAnimSpeedForced = 0; updateAnim(o, false); } return;
        case 23: {
            int d;
            if (a.p[0].hasExp) d = evalInt(a.p[0]);
            else {
                int mask = a.p[0].i1; std::vector<int> ds;
                for (int k = 0; k < 32; k++) if ((mask >> k) & 1) ds.push_back(k);
                d = ds.empty() ? 0 : ds[random((int)ds.size())];
            }
            o->rcDir = ((d % 32) + 32) % 32; updateAnim(o, false); return;
        }
        case 24: destroyObject(o); return;
        case 13: selectMove(o, a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1); return;          // select movement
        case 28: o->flashMs = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].i1; o->flashAcc = 0; o->shown = o->flashMs <= 0; return;   // flash
        case 29: case 30: {   // shoot an object in the shooter's direction / toward a position
            Param& p = a.p[0]; int x, y, l, d;
            int px = p.posX, py = p.posY; x = o->x + offX(o) + px; y = o->y + offY(o) + py; l = o->layer; (void)d;
            if (gWorld && (p.posFlags & 2)) { int ax, ay; actionPoint(o, ax, ay); x += ax; y += ay; }
            Obj* b = createObject(p.cdpOi, x, y, l, p.cdpHFII); if (!b) return; b->x -= offX(b); b->y -= offY(b);
            b->rcDir = gWorld && hi == 29 && !(p.posFlags & 4) ? maskDir(this, p.posDir) : o->rcDir;   // own direction, or the shooter's (flag 4)
            if (hi == 30 && a.p.size() > 1) { int tx, ty, tl, td; if (readPosition(this, a.p[1], tx, ty, tl, td)) { double ang = atan2(-(double)(ty - y), (double)(tx - x)); int dd = (int)lround(ang * 16.0 / M_PI); b->rcDir = ((dd % 32) + 32) % 32; } } static MoveDef shot; shot.type = 4; shot.moveAtStart = 1; shot.mbSpeed = p.shootSpeed; shot.mbDecelerate = 0; shot.dirAtStart = 0;
            b->mv = &shot; b->mvType = 4; b->ballSpeed = p.shootSpeed << 8; b->rcSpeed = p.shootSpeed; b->mvStopped = false;
            if (b->oil && b->oil->selStamp == evtCount) b->oil->sel.push_back(b); else setSelection(p.cdpOi, {b});
            return;
        }
        case 11: { OIDef* d = o->def; if (o->mv && !d->moves.empty()) { int cur = (int)(o->mv - &d->moves[0]); if (cur + 1 < (int)d->moves.size()) selectMove(o, cur + 1); } return; }   // next movement (no wrap)
        case 12: { OIDef* d = o->def; if (o->mv && !d->moves.empty()) { int cur = (int)(o->mv - &d->moves[0]); if (cur > 0) selectMove(o, cur - 1); } return; }    // previous movement
        case 9: { o->rcDir = (o->rcDir + 16) & 31; if (o->mv && o->mv->type == 5) pathStop(o); return; }   // bounce
        case 26: o->shown = false; o->flashMs = 0; return;
        case 27: o->shown = true; o->visible = true; o->flashMs = 0; return;
        case 31: case 32: case 33: {
            int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            Value* v = objValue(o, idx); if (!v) return;
            Value w = evalExpr(a.p[1].exp);
            if (hi == 31) *v = w; else if (hi == 32) *v = vAddPub(*v, w); else *v = vSubPub(*v, w);
            return;
        }
        case 34: {
            int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            Param& st = a.p[2];
            if (actionLoopIdx == 0) st.i1 = evalInt(a.p[1]); else st.i1++;
            Value* v = objValue(o, idx); if (v) *v = Value(st.i1);
            return;
        }
        case 35: o->flags |= 1u << (evalInt(a.p[0]) & 31); return;
        case 36: o->flags &= ~(1u << (evalInt(a.p[0]) & 31)); return;
        case 37: o->flags ^= 1u << (evalInt(a.p[0]) & 31); return;
        case 40: {
            int f = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            if (!o->hasAnim) return;
            int nf = o->raAnimNumberOfFrame; if (f >= nf) f = nf - 1; if (f < 0) f = 0;
            o->raAnimFrameForced = f + 1; updateAnim(o, false); return;
        }
        case 41: if (o->hasAnim) { o->raAnimFrameForced = 0; updateAnim(o, false); } return;
        case 49: { int idx = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; std::string* s = objString(o, idx); if (s) *s = evalStr(a.p[1]); return; }
        case 57: o->z = ++zCounter; return;
        case 58: { int mn = 0; for (Obj* x : objects) mn = std::min(mn, x->z); o->z = mn - 1; return; }
        case 59: case 60: {
            Obj* other = nullptr;
            const std::vector<OIL*>& ls = oilsOf(a.p[0].oi);
            for (OIL* l : ls) { auto& s = selected(l); if (!s.empty()) { other = s[0]; break; } }
            if (!other || other == o) return;
            if (hi == 59) { if (o->z > other->z) { for (Obj* x : objects) if (x->z >= other->z && x != o) x->z++; o->z = other->z - 1; } }
            else { if (o->z < other->z) { for (Obj* x : objects) if (x->z <= other->z && x != o) x->z--; o->z = other->z + 1; } }
            return;
        }
        case 61: { int l = evalInt(a.p[0]) - 1; if (l >= 0 && l < (int)fr->layers.size()) { o->layer = l; o->z = ++zCounter; } return; }
        case 63: if (gWorld && !a.p.empty() && !a.p[0].hasExp && !a.p[0].str.empty()) {   // effect by name
            const std::string e = lower(a.p[0].str); int v = e == "add" ? 9 : e == "invert" ? 2 : e == "mono" ? 11 : e == "sub" ? 10 : 0;
            o->effect = v; o->ink = (o->ink & ~0xFF) | v; return; }
        { int v = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1; o->effect = v; o->ink = (o->ink & ~0xFF) | (v & 0xFF); return; }
        case 65: { int v = evalInt(a.p[0]); o->blend = std::max(0, std::min(255, v)); return; }
        case 76: {  // for each
            int id = a.p[0].s1;
            for (auto& fe : forEachPending) if (fe.first == id) { fe.second.push_back(o); return; }
            forEachPending.push_back({id, {o}});
            return;
        }
        default: break;
    }
    if (lo == 2 || lo >= 32) {
        if (hi == 85 && lo == 2) { float s = (float)evalDbl(a.p[0]); o->scaleX = o->scaleY = s; return; }
        if (hi == 86 && lo == 2) { o->scaleX = (float)evalDbl(a.p[0]); return; }
        if (hi == 87 && lo == 2) { o->scaleY = (float)evalDbl(a.p[0]); return; }
        if (hi == 88 && lo == 2) { o->angle = (float)evalDbl(a.p[0]); return; }
    }
    if (lo == 7) {
        if (hi == 80) { setCounter(o, evalExpr(a.p[0].exp)); return; }
        if (hi == 81) { setCounter(o, vAddPub(o->cval, evalExpr(a.p[0].exp))); return; }
        if (hi == 82) { setCounter(o, vSubPub(o->cval, evalExpr(a.p[0].exp))); return; }
        if (hi == 83) { o->cmin = evalInt(a.p[0]); return; }
        if (hi == 84) { o->cmax = evalInt(a.p[0]); return; }
    }
    if (lo == 3) {
        if (hi == 88 || hi == 89) { o->text = evalStr(a.p[0]); return; }
        if (hi == 84) {  // set paragraph
            int k = a.p[0].hasExp ? evalInt(a.p[0]) : a.p[0].s1;
            auto& T = o->def->texts; if (k >= 0 && k < (int)T.size()) { o->textCur = k; o->text = T[k].text; }
            return;
        }
        if (hi == 85 || hi == 86) { auto& T = o->def->texts; if (T.empty()) return; int k = o->textCur + (hi == 85 ? -1 : 1); k = std::max(0, std::min(k, (int)T.size() - 1)); o->textCur = k; o->text = T[k].text; return; }
    }
    if (lo >= 32 && hi >= 80) { if (o->ext) extAction(this, o, hi - 80, a); return; }
    LOG("unhandled object action type %d num %d\n", lo, hi);
}

// ------------------------------------------------------------ group evaluation
static int gTraceFrom = -2, gTraceTo = 0;
void Run::callActions(int gi) {
    Group& g = fr->groups[gi];
    if (gTraceFrom == -2) { gTraceFrom = ENVC("FNAF_TRACE") ? atoi(ENVC("FNAF_TRACE")) : -1; gTraceTo = ENVC("FNAF_TRACE_TO") ? atoi(ENVC("FNAF_TRACE_TO")) : 0x7fffffff; }
    if (gTraceFrom >= 0 && timer >= gTraceFrom && timer <= gTraceTo && (!ENVC("FNAF_TRACE_FRAME") || atoi(ENVC("FNAF_TRACE_FRAME")) == frameIndex)) LOG("t=%d L%d fire #%d line %d\n", (int)timer, loopCount, gi, g.line);
    if (g.flags & 2) {   // not always
        int prev = g.inhibit; g.inhibit = loopCount;
        if (loopCount == prev || loopCount - 1 == prev) return;
    }
    childPending = false; childParam = nullptr;
    actionOn = true;
    std::map<size_t, std::vector<Obj*>> createAt;
    // Objects made by this event, with the number of the action that made them. An action that stands before it must
    // not reach them when the list is repeated: "destroy the old box, create a new one" destroyed the new one too.
    std::map<Obj*, size_t> born;
    auto run = [&](Evt& a, size_t i) {
        size_t n = objects.size(); execAction(a);
        for (size_t q = n; q < objects.size(); q++) born.emplace(objects[q], i);
    };
    for (int k = 0; ; k++) {
        bool any = false;
        for (size_t i = 0; i < g.a.size(); i++) {
            Evt& a = g.a[i];
            if (fr == nullptr) return;
            if ((short)(a.code & 0xFFFF) < 0) {
                if (gWorld && a.code == CODE(-5, 0) && !a.p.empty() && a.p[0].posParent != -1) {
                    // Fusion repeats "create at an object's position" for every selected object (the swirls of
                    // Jumpscare appear over all enemies, not only the first)
                    if (k == 0) {
                        const std::vector<OIL*>& ls = oilsOf(a.p[0].posParent);
                        for (OIL* l : ls) for (Obj* o : selected(l)) if (!o->dead) {
                            bool same = false;   // several on the very same spot (eight stars that have flown together): one is enough
                            for (Obj* q : createAt[i]) if (q->x == o->x && q->y == o->y && q->layer == o->layer) { same = true; break; }
                            if (!same) createAt[i].push_back(o);
                        }
                    }
                    auto& ps = createAt[i];
                    if (k < (int)ps.size()) { if (!ps[k]->dead) { actObj = ps[k]; actOil = ps[k]->oil; actionLoopIdx = k; run(a, i); } any = true; }
                    else if (k == 0) { actObj = nullptr; actOil = nullptr; actionLoopIdx = 0; run(a, i); }
                    continue;
                }
                if (k == 0) { actObj = nullptr; actOil = nullptr; actionLoopIdx = 0; run(a, i); }
                continue;
            }
            Obj* o = nullptr;
            { size_t at = k; for (OIL* l : oilsOf(a.oi)) { auto& s = selected(l); if (!o && at < s.size()) o = s[at]; at -= std::min(at, s.size()); } }
            if (o) {
                if (o->dead && a.code != CODE(2, 24)) { any = true; continue; }
                if (!born.empty()) { auto b = born.find(o); if (b != born.end() && b->second > i) { any = true; continue; } }
                actObj = o; actOil = o->oil; actionLoopIdx = k;
                run(a, i);
                any = true;
            }
        }
        if (!any || k > 4096) break;
        if (nextFrame >= 0 && false) break;
    }
    actionOn = false; actObj = nullptr; actOil = nullptr;
    // pending foreach loops
    if (!forEachPending.empty()) {
        auto pend = forEachPending; forEachPending.clear();
        for (auto& fe : pend) runForEach(fe.first, fe.second);
    }
    if (childPending && childParam && childLists.count(gi)) {
        if ((g.flags & 128) && (g.flags & 0x8000) && false) return;
        childPending = false;
        Param* cp = childParam; childParam = nullptr;
        std::map<OIL*, std::vector<Obj*>> m;
        for (size_t i = 0; i + 1 < cp->ois.size(); i += 2) {
            short oi = cp->ois[i];
            const std::vector<OIL*>& ls = oilsOf(oi);
            for (OIL* l : ls) m[l] = selected(l);
        }
        // also inherit outer saved selections
        if (!childStack.empty()) for (auto& kv : childStack.back()) if (!m.count(kv.first)) m[kv.first] = kv.second;
        childStack.push_back(m);
        SelSave s = saveSel(this);
        runList(childLists[gi]);
        restoreSel(this, s);
        childStack.pop_back();
    }
}

// Freddy in Space, Square pressed: one shot of the present gun power, without waiting for the timer
void Run::fireGun() {
    for (int gi : fireGroups) {
        Group& g = fr->groups[gi];
        curGroup = &g; curGroupIndex = gi; newEvent();
        bool ok = true; for (auto& c : g.c) if (c.code != CODE(-4, -8) && !evalCond(c, false)) { ok = false; break; }
        if (ok) { callActions(gi); return; }
    }
}
void Run::buildQuick() {
    auto& G = fr->groups;
    quick.clear(); quickAt.assign(G.size() + 1, 0);
    for (size_t gi = 0; gi < G.size(); gi++) {
        quickAt[gi] = (int)quick.size();
        Group& g = G[gi]; bool hasOr = false;
        for (auto& c : g.c) if (c.code == CODE(-1, -25) || c.code == CODE(-1, -24)) hasOr = true;
        if (!hasOr) for (size_t i = 0; i < g.c.size(); i++) {
            Evt& c = g.c[i]; short lo = (short)(c.code & 0xFFFF), hi = (short)(c.code >> 16);
            QuickCond q; q.neg = c.neg(); q.cmp = 0; q.idx = 0; q.v = 0; q.l = nullptr; q.ls = nullptr;
            if (lo < 0) {
                if (c.code == CODE(-1, -1)) { if (q.neg) break; continue; }   // always
                if (c.code == CODE(-1, -6)) { q.k = QuickCond::ONCE; quick.push_back(q); }
                else if (c.code == CODE(-6, -7)) { q.k = QuickCond::CLICK; quick.push_back(q); }
                else if (c.code == CODE(-1, -16) && !c.p.empty()) { q.k = QuickCond::LOOP; q.v = c.p[0].s1; quick.push_back(q); if (!q.neg) continue; }
                break;
            }
            int a; bool ok = false;
            if (c.p.size() == 2 && c.p[0].code != 68 && (hi == -27 || hi == -42 || hi == -43) && c.p[1].hasExp && constant(c.p[1], q.v)) {
                ok = true; if (c.p[0].hasExp) ok = constant(c.p[0], a); else a = c.p[0].s1;
                if (a < 0 || a > 255) ok = false;
                q.k = QuickCond::VAR; q.idx = (short)a; q.cmp = c.p[1].exp.cmp;
            } else if (lo == 7 && hi == -81 && c.p.size() == 1 && c.p[0].hasExp && constant(c.p[0], q.v)) { ok = true; q.k = QuickCond::COUNTER; q.cmp = c.p[0].exp.cmp; }
            else if (hi == -3 && c.p.size() == 1 && c.p[0].code != 68) { ok = c.p[0].hasExp ? constant(c.p[0], q.v) : (q.v = c.p[0].s1, true); q.k = QuickCond::ANIM; }
            else if (hi == -2 && i > 0 && c.p.size() == 1 && c.p[0].code != 68) { ok = c.p[0].hasExp ? constant(c.p[0], q.v) : (q.v = c.p[0].s1, true); q.k = QuickCond::ANIMEND; }
            else if (hi == -7 && c.p.empty()) { ok = true; q.k = QuickCond::STOPPED; }
            else if (hi == -28 && c.p.empty()) { ok = true; q.k = QuickCond::HIDDEN; }
            else if (hi == -29 && c.p.empty()) { ok = true; q.k = QuickCond::SHOWN; }
            else if (hi == -32 && i == 0 && c.p.size() == 1 && c.p[0].code != 68 && constant(c.p[0], q.v)) { ok = true; q.k = QuickCond::NUMBER; q.cmp = c.p[0].exp.cmp; }
            if (!ok) break;
            if (c.oi >= 0) { q.l = getOil(c.oi); if (!q.l) q.k = QuickCond::NEVER; } else q.ls = &oilsOf(c.oi);
            quick.push_back(q);
        }
    }
    quickAt[G.size()] = (int)quick.size();
}
// true: a condition no object meets, so the event cannot happen now
bool Run::quickFails(int gi) const {
    for (int k = quickAt[gi], e = quickAt[gi + 1]; k < e; k++) {
        const QuickCond& q = quick[k];
        if (q.k == QuickCond::LOOP) { if ((curLoopId == q.v) == q.neg) return true; continue; }
        if (q.k == QuickCond::CLICK) return clickCount <= 0;
        if (q.k == QuickCond::ONCE) return (fr->groups[gi].flags & 1) != 0;
        if (q.k == QuickCond::NEVER) return true;
        OIL* const* L = q.l ? &q.l : q.ls->data(); const size_t n = q.l ? 1 : q.ls->size();
        if (q.k == QuickCond::NUMBER) { int c = 0; for (size_t i = 0; i < n; i++) c += (int)L[i]->objs.size(); if (compareInts(c, q.v, q.cmp) == q.neg) return true; continue; }
        bool any = false;
        for (size_t i = 0; i < n && !any; i++) for (const Obj* o : L[i]->objs) {
            if (o->dead) continue;
            bool r;
            switch (q.k) {
                case QuickCond::VAR: {
                    if (q.idx < (int)o->values.size()) { const Value& v = o->values[q.idx]; r = v.t == Value::INT ? compareInts(v.i, q.v, q.cmp) : compareValues(v, Value(q.v), q.cmp); }
                    else r = compareInts(0, q.v, q.cmp);
                    break; }
                case QuickCond::COUNTER: r = o->cval.t == Value::INT ? compareInts(o->cval.i, q.v, q.cmp) : compareValues(o->cval, Value(q.v), q.cmp); break;
                case QuickCond::ANIM: r = q.v == o->raAnimOn && o->raAnimNumberOfFrame != 0; break;
                case QuickCond::ANIMEND: r = q.v == o->raAnimOn && o->raAnimNumberOfFrame == 0; break;
                case QuickCond::STOPPED: r = !o->mv || (o->mv->type == 5 ? o->mtSpeed == 0 : o->mv->type == 4 ? o->rcSpeed == 0 : o->mvStopped); break;
                case QuickCond::HIDDEN: r = !o->visible || !o->shown || !layerOn(o); break;
                default: r = o->visible && o->shown && layerOn(o); break;
            }
            if (r != q.neg) { any = true; break; }
        }
        if (!any) return true;
    }
    return false;
}
bool Run::evalGroup(int gi) {
    if (!quickAt.empty() && quickFails(gi)) { newEvent(); return false; }
    Group& g = fr->groups[gi];
    if (!fireGroups.empty() && plat::spaceManual && !plat::fireHeld && std::find(fireGroups.begin(), fireGroups.end(), gi) != fireGroups.end()) return false;
    if (g.flags & 0x4000) return false;
    if (g.c.empty()) return false;
    curGroup = &g; curGroupIndex = gi;
    newEvent();
    // OR handling
    if (g.hasOr < 0) { g.hasOr = 0; for (auto& c : g.c) if (c.code == CODE(-1, -25) || c.code == CODE(-1, -24)) { g.hasOr = 1; break; } }
    const bool hasOr = g.hasOr == 1;
    if (!hasOr) {
        static int dbgG = ENVC("FNAF_CDEBUG") ? atoi(ENVC("FNAF_CDEBUG")) : -1;
        for (size_t i = 0; i < g.c.size(); i++) {
            if (!evalCond(g.c[i], i == 0)) { if (gi == dbgG || (ENVC("FNAF_CLICKLOG") && i > 0 && g.c[0].code == CODE(-6, -7))) LOG("L%d #%d fails at cond %d\n", loopCount, gi, (int)i); return false; }
            if (fr == nullptr) return false;
        }
        callActions(gi);
        return true;
    }
    // OR blocks: union of selections from true blocks
    std::map<OIL*, std::vector<Obj*>> uni;
    bool anyTrue = false;
    size_t i = 0;
    bool firstBlock = true;
    while (i < g.c.size()) {
        size_t j = i;
        while (j < g.c.size() && g.c[j].code != CODE(-1, -25) && g.c[j].code != CODE(-1, -24)) j++;
        newEvent();
        bool ok = true;
        for (size_t k = i; k < j; k++) if (!evalCond(g.c[k], firstBlock && k == i)) { ok = false; break; }
        if (ok) {
            anyTrue = true;
            for (OIL* l : touched) if (l->selStamp == evtCount) {
                auto& u = uni[l];
                for (Obj* o : l->sel) if (std::find(u.begin(), u.end(), o) == u.end()) u.push_back(o);
            }
        }
        firstBlock = false;
        i = j + 1;
    }
    if (!anyTrue) return false;
    newEvent();
    for (auto& kv : uni) { kv.first->sel.swap(kv.second); stamp(kv.first); }
    callActions(gi);
    return true;
}

void Run::runList(const std::vector<int>& list) {
    for (int gi : list) {
        if (fr == nullptr) return;
        Group& g = fr->groups[gi];
        bool fired = evalGroup(gi);
        if (fired && (g.flags & 128) && (g.flags & 0x8000)) return;   // else-if chain break
    }
}

void Run::runTrigger(const std::vector<int>& groups) {
    SelSave s = saveSel(this);
    for (int gi : groups) { evalGroup(gi); }
    restoreSel(this, s);
}

void Run::fireObjectTrigger(int code, Obj* o, int param0) {
    short hi = (short)(code >> 16);
    int saveT = curTrigger; Obj* saveO = trigObj; int saveP = trigParam0;
    trigObj = o; trigParam0 = param0;
    if (hi == -2) {
        curTrigger = 4;
        auto it = codeTriggers.find(-2 << 16);
        if (it != codeTriggers.end()) {
            std::vector<int> mine;
            for (int gi : it->second) {
                Evt& c = fr->groups[gi].c[0];
                const std::vector<OIL*>& ls = oilsOf(c.oi);
                if (std::find(ls.begin(), ls.end(), o->oil) != ls.end()) mine.push_back(gi);
            }
            if (!mine.empty()) runTrigger(mine);
        }
    } else if (hi == -20 || hi == -21) {
        curTrigger = 5; trigParam0 = hi;
        auto it = codeTriggers.find(hi << 16);
        if (it != codeTriggers.end()) runTrigger(it->second);
    }
    curTrigger = saveT; trigObj = saveO; trigParam0 = saveP;
}

void Run::fireExtTrigger(Obj* o, int num) {
    int code = CODE(o->type, -(81 + num));
    auto it = codeTriggers.find(code);
    if (it == codeTriggers.end()) return;
    int saveT = curTrigger; Obj* saveO = trigObj; int saveP = trigParam0;
    curTrigger = 6; trigObj = o; trigParam0 = code;
    runTrigger(it->second);
    curTrigger = saveT; trigObj = saveO; trigParam0 = saveP;
}

void Run::startLoop(int id, int count) {
    auto it = loopTriggers.find(id);
    SelSave s = saveSel(this);
    int saveId = curLoopId; int saveTrig = curTrigger;
    loopStopped[id] = false;
    for (int i = 0; count < 0 || i < count; i++) {
        loopIndex[id] = i;
        curLoopId = id; curTrigger = 0;
        if (it != loopTriggers.end()) for (int gi : it->second) { evalGroup(gi); if (fr == nullptr) break; }
        if (loopStopped[id] || fr == nullptr) break;
        if (i > 1000000) break;
    }
    curLoopId = saveId; curTrigger = saveTrig;
    restoreSel(this, s);
}

void Run::runForEach(int id, std::vector<Obj*>& list) {
    // groups with EXTONLOOP id as first condition (anywhere in top list)
    std::vector<int> groups;
    for (size_t gi = 0; gi < fr->groups.size(); gi++) {
        auto& g = fr->groups[gi];
        if (!g.c.empty() && (short)(g.c[0].code >> 16) == -41 && (short)(g.c[0].code & 0xFFFF) >= 2 && !g.c[0].p.empty() && g.c[0].p[0].s1 == id) groups.push_back((int)gi);
    }
    SelSave s = saveSel(this);
    int saveId = curLoopId;
    for (Obj* o : list) {
        if (o->dead) continue;
        forEachCur[id] = o;
        curLoopId = -1000 - id;
        for (int gi : groups) evalGroup(gi);
        if (fr == nullptr) break;
    }
    forEachCur.erase(id);
    curLoopId = saveId;
    restoreSel(this, s);
}

// ------------------------------------------------------------ main loop
void extHandleAll(Run* rh);

bool Run::step() {
    loopCount++; totalLoops++;
    flushDestroyed(); mouseDown = plat::mouseDown();
    // input
    mouseX = plat::mouseX() + winX; mouseY = plat::mouseY() + winY;
    clickCount = plat::mouseClicked() ? 1 : 0;
    if (const char* at = ENVC("FNAF_AUTOTAP")) {   // test helper: tap a random visible, stopped object of that name every 1.2 s
        static int last = 0; if ((int)timer < last) last = 0;
        if ((int)timer - last >= 1200) {
            std::vector<Obj*> c; for (Obj* o : objects) if (!o->dead && o->visible && o->shown && o->def->name == at && (!o->mv || o->mtSpeed == 0)) c.push_back(o);
            if (!c.empty()) { Obj* o = c[random((int)c.size())]; last = (int)timer; int a, b, x2, y2; bbox(o, a, b, x2, y2); mouseX = (a + x2) / 2; mouseY = (b + y2) / 2; clickCount = 1; }
        }
    }
    for (int k = 0; k < 256; k++) { bool d = plat::keyDown(k); keysPressed[k] = d && !keys[k]; keys[k] = d; }
    // extensions & animations
    for (size_t i = 0; i < extObjs.size(); i++) { Obj* o = extObjs[i]; if (!o->dead && o->ext) o->ext->handle(this); }
    moveObjects();
    for (size_t i = 0; i < objects.size(); i++) { Obj* o = objects[i]; if (o->dead || !o->hasAnim) continue;
        // a still picture whose animation, direction and speed are what they were: nothing to do
        if (o->raAnimNumberOfFrame == 0 && o->rcAnim != 1 && o->rcAnim == o->raAnimOn && o->rcDir == o->raAnimDir && !(o->raAnimForced | o->raAnimDirForced | o->raAnimSpeedForced | o->raAnimFrameForced)) continue;
        animate(o); }
    if (nextFrame >= 0) return true;
    // start-of-frame events
    if (loopCount == 1) { curTrigger = 2; runTrigger(startTriggers); curTrigger = 0; }
    // timer events
    for (size_t i = 0; i < timerEvents.size();) {
        if (timer >= timerEvents[i].at) {
            trigString = timerEvents[i].name;
            timerEvents.erase(timerEvents.begin() + i);
            curTrigger = 3;
            auto it = codeTriggers.find(CODE(-4, -6));
            if (it != codeTriggers.end()) runTrigger(it->second);
            curTrigger = 0;
        } else i++;
    }
    if (nextFrame >= 0) return true;
    // main events
    curTrigger = 0;
    runList(topList);
    for (size_t i = 0; i < extObjs.size(); i++) { Obj* o = extObjs[i]; if (!o->dead && o->ext) o->ext->endLoop(this); }
    flushDestroyed();
    if (ENVC("FNAF_HASH")) {   // test: fingerprint of the whole game state, to compare two builds
        static uint64_t h = 1469598103934665603ull; auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(rndSeed); mix(objects.size()); mix((uint64_t)winX << 20 ^ winY);
        for (Obj* o : objects) {
            mix(o->oi); mix((uint32_t)o->x); mix((uint32_t)o->y); mix(o->z); mix(o->layer); mix(o->img); mix(o->visible * 2 + o->shown); mix(o->blend); mix(o->rcDir); mix(o->raAnimOn); mix(o->raAnimFrame); mix(o->flags); mix(o->ink);
            for (size_t k = 0; k < o->values.size(); k++) if (double d = o->values[k].getDouble()) { mix(k); mix((uint64_t)(int64_t)(d * 1000)); } mix((uint64_t)(int64_t)(o->cval.getDouble() * 1000)); for (char c : o->text) mix((uint8_t)c);
        }
        if (loopCount % 60 == 0) LOG("hash f%d L%d %016llx n=%d\n", frameIndex, loopCount, (unsigned long long)h, (int)objects.size());
    }
    return !quit;
}
