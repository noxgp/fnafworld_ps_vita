#include <sstream>
#include <set>
// FNaF3 Vita port - SDL2 platform: rendering, audio, input, main loop
#include "run.hpp"
#include <SDL2/SDL.h>
#include <cstdarg>
#include <list>
#include <memory>
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/io/stat.h>
#include <psp2/apputil.h>
#include <psp2/touch.h>
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

// ------------------------------------------------------------ paths / log
#ifdef __vita__
extern "C" { int _newlib_heap_size_user = 72 * 1024 * 1024; }
static std::string DATA_DIR_S = "app0:data/";
#define DATA_DIR DATA_DIR_S.c_str()
static const char* FONT_DIR = "app0:data/";
static const char* SAVE_DIR = "ux0:data/fnafworld/";
#else
static std::string DATA_DIR_S = "fnafworld_data/game/";
static std::string SAVE_DIR_S = "save/";
static std::string FONT_DIR_S = "vpk/data/";
#define FONT_DIR FONT_DIR_S.c_str()
#define DATA_DIR DATA_DIR_S.c_str()
#define SAVE_DIR SAVE_DIR_S.c_str()
#endif
static FILE* gLog = nullptr;
void logf_(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char buf[2048]; vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (!gLog) gLog = fopen((std::string(SAVE_DIR) + "log.txt").c_str(), "w");
    if (gLog) { fputs(buf, gLog); fflush(gLog); }
#ifndef __vita__
    fputs(buf, stderr);
#endif
}
std::string data_path(const char* n) { return std::string(DATA_DIR) + n; }
std::string font_path(const char* n) { return std::string(FONT_DIR) + n; }
std::string save_path(const char* n) { return std::string(SAVE_DIR) + n; }
namespace plat { std::string bindFile() { return save_path("controls.cfg"); } }
uint64_t now_ms() { return SDL_GetTicks64(); }

static std::vector<uint8_t> readFile(const std::string& p) {
    std::vector<uint8_t> v; FILE* f = fopen(p.c_str(), "rb"); if (!f) return v;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    v.resize(n); if (n && fread(v.data(), 1, n, f) != (size_t)n) v.clear(); fclose(f); return v;
}

// ------------------------------------------------------------ graphics
extern bool gWorld;
// the on-screen d-pad of FNaF World's overworld: four arrow buttons (and any base picture under them)
static bool isStickPart(Obj* o) {
    const std::string& n = o->def->name;
    return n == "button up" || n == "button down" || n == "button left" || n == "button right" || n == "dir keypad" || n == "dir keypad 2" || n == "dpad" || n == "d-pad" || n == "joystick";
}
namespace gfx {
static SDL_Window* win = nullptr;
static SDL_Renderer* ren = nullptr;
static SDL_Surface* headSurf = nullptr;
static int AW = 1024, AH = 768, SW = 960, SH = 544;
static float scx = 1, scy = 1;
static FILE* pak = nullptr;
static std::vector<ImgInfo> infos;
struct Tex { SDL_Texture* t = nullptr; size_t bytes = 0; std::list<int>::iterator it; };
static std::unordered_map<int, Tex> texs;
static std::list<int> lru;
static size_t texBytes = 0;
const char* dbgName = ""; int texMade = 0; int gRunTimer = 0;
#ifdef __vita__
static size_t TEX_BUDGET = 190u << 20;
#else
static size_t TEX_BUDGET = 400u << 20;
#endif
static std::unordered_map<int, std::vector<uint8_t>> masks;
static const std::map<int, FontDef>* fontDefs = nullptr;

void setFonts(const std::map<int, FontDef>* f) { fontDefs = f; }

bool init(int appW, int appH, int screenW, int screenH) {
    AW = appW; AH = appH; SW = screenW; SH = screenH;
    bool headless = ENVC("FNAF_HEADLESS") != nullptr;
    if (headless) {
        headSurf = SDL_CreateRGBSurfaceWithFormat(0, SW, SH, 32, SDL_PIXELFORMAT_ABGR8888);
        ren = SDL_CreateSoftwareRenderer(headSurf);
    } else {
        win = SDL_CreateWindow("FNaF World", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SW, SH, SDL_WINDOW_SHOWN);
        if (!win) { LOG("window: %s\n", SDL_GetError()); return false; }
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    }
    if (!ren) { LOG("renderer: %s\n", SDL_GetError()); return false; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    scx = (float)SW / AW; scy = (float)SH / AH;
    SDL_RenderSetScale(ren, scx, scy);
    pak = fopen(data_path("images.pak").c_str(), "rb");
    if (!pak) { LOG("no images.pak\n"); return true; }
    char hdr[8]; fread(hdr, 1, 8, pak);
    uint32_t n; memcpy(&n, hdr + 4, 4);
    infos.resize(n);
    std::vector<uint8_t> tab(n * 28); fread(tab.data(), 1, tab.size(), pak);
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* e = &tab[i * 28];
        ImgInfo& ii = infos[i];
        memcpy(&ii.off, e, 4); memcpy(&ii.sz, e + 4, 4);
        uint16_t u[5]; memcpy(u, e + 8, 10); int16_t s[4]; memcpy(s, e + 18, 8);
        ii.tf = u[0]; ii.tw = u[1]; ii.th = u[2]; ii.w = u[3]; ii.h = u[4]; ii.hx = s[0]; ii.hy = s[1]; ii.ax = s[2]; ii.ay = s[3];
    }
    LOG("pak images %u\n", n);
    return true;
}
static void streamStop();
void shutdown() { streamStop(); if (pak) fclose(pak); }
// pictures the port draws itself (Vita Options buttons and panels), above all pak handles
static const int CUSTOM_BASE = 1 << 20;
static std::vector<ImgInfo> cinfos; static std::vector<SDL_Texture*> ctexs;
const ImgInfo* info(int h) {
    if (h >= CUSTOM_BASE) { h -= CUSTOM_BASE; return h < (int)cinfos.size() ? &cinfos[h] : nullptr; }
    if (h >= 0) h &= FX_INVERT - 1;
    if (h < 0 || h >= (int)infos.size() || infos[h].sz == 0) return nullptr; return &infos[h];
}
int makeImage(int w, int h, const uint8_t* rgba) {
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return -1;
    SDL_UpdateTexture(t, nullptr, rgba, w * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    ImgInfo ii; ii.sz = 1; ii.tf = 1; ii.tw = w; ii.th = h; ii.w = w; ii.h = h;
    cinfos.push_back(ii); ctexs.push_back(t);
    return CUSTOM_BASE + (int)ctexs.size() - 1;
}

static void evict() {
    while (texBytes > TEX_BUDGET && !lru.empty()) {
        int h = lru.back(); lru.pop_back();
        auto it = texs.find(h);
        if (it != texs.end()) { SDL_DestroyTexture(it->second.t); texBytes -= it->second.bytes; texs.erase(it); }
    }
}
void flushCache() { for (auto& kv : texs) SDL_DestroyTexture(kv.second.t); texs.clear(); lru.clear(); texBytes = 0; }

static void slowIo(size_t bytes) { static int on = ENVC("FNAF_SLOWIO") ? 1 : 0; if (on) SDL_Delay(2 + (Uint32)(bytes / 12000)); }   // test: a memory card of 12 MB/s
static std::vector<uint8_t> blobOf(int h) {
    slowIo(info(h) ? info(h)->sz : 0);
    std::vector<uint8_t> b; const ImgInfo* ii = info(h); if (!ii) return b;
    b.resize(ii->sz);
    fseek(pak, ii->off, SEEK_SET);
    if (fread(b.data(), 1, ii->sz, pak) != ii->sz) b.clear();
    return b;
}

// ---- background prefetch: a thread reads texture data, the main loop uploads it
static SDL_Thread* pfThread = nullptr;
static SDL_mutex* pfMutex = nullptr;
static std::vector<int> pfList;
static std::vector<std::pair<int, std::vector<uint8_t>>> pfReady;
static size_t pfReadyBytes = 0;
static volatile bool pfStop = false, pfDone = true;
static SDL_Texture* makeTex(int h, std::vector<uint8_t>& b);
static int pfMain(void*) {
    FILE* f = fopen(data_path("images.pak").c_str(), "rb");
    if (!f) return 0;
    for (int h : pfList) {
        if (pfStop) break;
        const ImgInfo* ii = info(h); if (!ii) continue;
        while (!pfStop) { SDL_LockMutex(pfMutex); size_t rb = pfReadyBytes; SDL_UnlockMutex(pfMutex); if (rb < (24u << 20)) break; SDL_Delay(4); }
        std::vector<uint8_t> b(ii->sz);
        fseek(f, ii->off, SEEK_SET);
        if (fread(b.data(), 1, ii->sz, f) != ii->sz) continue;
        SDL_LockMutex(pfMutex); pfReadyBytes += b.size(); pfReady.emplace_back(h, std::move(b)); SDL_UnlockMutex(pfMutex);
    }
    fclose(f);
    pfDone = true;
    return 0;
}
static void pfJoin() { if (pfThread) { SDL_WaitThread(pfThread, nullptr); pfThread = nullptr; } }
void pump(size_t maxBytes) {
    if (!pfMutex) return;
    size_t done = 0;
    while (done < maxBytes) {
        std::pair<int, std::vector<uint8_t>> e;
        SDL_LockMutex(pfMutex);
        if (pfReady.empty()) { SDL_UnlockMutex(pfMutex); break; }
        e = std::move(pfReady.front()); pfReady.erase(pfReady.begin()); pfReadyBytes -= e.second.size();
        SDL_UnlockMutex(pfMutex);
        if (!texs.count(e.first)) makeTex(e.first, e.second);
        done += e.second.size();
    }
}
void prefetchAsync(const std::vector<int>& imgs) {
    if (!pfMutex) pfMutex = SDL_CreateMutex();
    pfStop = true; while (pfThread && !pfDone) { pump((size_t)-1); SDL_Delay(1); } pfJoin(); pfStop = false;
    pump((size_t)-1);
    pfList.clear();
    size_t total = texBytes;
    for (int h : imgs) { const ImgInfo* ii = info(h); if (!ii || texs.count(h)) continue; if (total + ii->sz > TEX_BUDGET) break; total += ii->sz; pfList.push_back(h); }
    LOG("prefetch %d images\n", (int)pfList.size());
    if (!pfList.empty()) { pfDone = false; pfThread = SDL_CreateThread(pfMain, "prefetch", nullptr); }
}

static SDL_Texture* tex(int h) {
    if (h >= CUSTOM_BASE) return h - CUSTOM_BASE < (int)ctexs.size() ? ctexs[h - CUSTOM_BASE] : nullptr;
    auto it = texs.find(h);
    if (it != texs.end()) { lru.erase(it->second.it); lru.push_front(h); it->second.it = lru.begin(); return it->second.t; }
    const ImgInfo* ii = info(h); if (!ii) return nullptr;
    std::vector<uint8_t> b = blobOf(h); if (b.empty()) return nullptr;
    if (ENVC("FNAF_SYNCLOG")) LOG("sync t=%d %d <%s> %.0fKB cache %.1fMB\n", gRunTimer, h, dbgName, ii->sz/1024.0, texBytes/1048576.0);
    return makeTex(h, b);
}
static size_t maskBytes = 0;
static std::vector<uint8_t>& makeMask(int h, const ImgInfo& ii, const std::vector<uint8_t>& b) {   // opacity of every pixel
    if (maskBytes > (40u << 20)) { masks.clear(); maskBytes = 0; }
    maskBytes += (size_t)ii.tw * ii.th;
    int stride = (ii.tw + 7) & ~7;
    std::vector<uint8_t> m((size_t)ii.tw * ii.th);
    if (!b.empty()) for (int y = 0; y < ii.th; y++) for (int x = 0; x < ii.tw; x++) {
        size_t q = (size_t)y * stride + x;
        m[(size_t)y * ii.tw + x] = ii.tf == 1 ? b[q * 4 + 3] : (b[q * 2] & 15) * 17;
    }
    return masks[h] = std::move(m);
}
static SDL_Texture* makeTex(int h, std::vector<uint8_t>& b) {
    const ImgInfo* ii = info(h); if (!ii) return nullptr;
    int stride = (ii->tw + 7) & ~7;
    if (const int fx = h & (FX_INVERT | FX_MONO)) {   // negative or grey copy of a picture
        if (ii->tf == 1) for (size_t q = 0; q + 3 < b.size(); q += 4) {
            if (fx == FX_INVERT) for (int c = 0; c < 3; c++) b[q + c] ^= 255;
            else { uint8_t g = (uint8_t)((b[q] * 77 + b[q + 1] * 150 + b[q + 2] * 29) >> 8); b[q] = b[q + 1] = b[q + 2] = g; }
        } else if (ii->tf == 2) for (size_t q = 0; q + 1 < b.size(); q += 2) {
            uint16_t v = (uint16_t)(b[q] | b[q + 1] << 8);
            if (fx == FX_INVERT) v ^= 0xFFF0;
            else { int g = ((v >> 12) * 77 + (v >> 8 & 15) * 150 + (v >> 4 & 15) * 29) >> 8; v = (uint16_t)(g << 12 | g << 8 | g << 4 | (v & 15)); }
            b[q] = v & 255; b[q + 1] = v >> 8;
        }
    }
    if (stride > ii->tw) {
        const int bp = ii->tf == 1 ? 4 : 2;
        if (b.size() >= (size_t)stride * ii->th * bp) for (int y = 0; y < ii->th; y++) { uint8_t* r = &b[(size_t)y * stride * bp]; for (int c = ii->tw; c < stride; c++) memcpy(r + c * bp, r + (ii->tw - 1) * bp, bp); }
    }
    Uint32 fmt = ii->tf == 1 ? SDL_PIXELFORMAT_ABGR8888 : (ii->tf == 2 ? SDL_PIXELFORMAT_RGBA4444 : SDL_PIXELFORMAT_RGB565);
    int bpp = ii->tf == 1 ? 4 : 2;
    SDL_Texture* t = SDL_CreateTexture(ren, fmt, SDL_TEXTUREACCESS_STATIC, stride, ii->th);
    if (!t) { LOG("tex create fail %d: %s\n", h, SDL_GetError()); return nullptr; }
    SDL_UpdateTexture(t, nullptr, b.data(), stride * bpp);
    SDL_SetTextureBlendMode(t, ii->tf == 3 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    Tex tx; tx.t = t; tx.bytes = (size_t)stride * ii->th * bpp;
    if (::gWorld && ii->tf == 2 && ii->sz <= (48u << 10) && !masks.count(h)) makeMask(h, *ii, b);   // small pictures are often collision-tested: no second file read
    lru.push_front(h); tx.it = lru.begin();
    texs[h] = tx; texBytes += tx.bytes; texMade++;
    evict();
    return t;
}

// ---- streaming (FNaF World): a background thread reads the pictures the game is about to show; the main loop
// turns a few of them into textures per screen frame. Without it every new animation frame is a file read in the
// middle of a battle.
static SDL_Thread* stThread = nullptr; static SDL_mutex* stMutex = nullptr; static SDL_cond* stCond = nullptr;
static std::deque<int> stQueue; static std::unordered_set<int> stPending;   // waiting; waiting, being read or ready
static std::deque<std::pair<int, std::vector<uint8_t>>> stReady; static size_t stReadyBytes = 0;
static bool stQuit = false;
static int streamMain(void*) {
    FILE* f = fopen(data_path("images.pak").c_str(), "rb");
    SDL_LockMutex(stMutex);
    while (!stQuit) {
        if (stQueue.empty() || stReadyBytes > (8u << 20)) { SDL_CondWait(stCond, stMutex); continue; }
        int h = stQueue.front(); stQueue.pop_front();
        SDL_UnlockMutex(stMutex);
        const ImgInfo* ii = info(h); std::vector<uint8_t> b;
        if (f && ii) { slowIo(ii->sz); b.resize(ii->sz); fseek(f, ii->off, SEEK_SET); if (fread(b.data(), 1, ii->sz, f) != ii->sz) b.clear(); }
        SDL_LockMutex(stMutex);
        stReadyBytes += b.size(); stReady.emplace_back(h, std::move(b));
    }
    SDL_UnlockMutex(stMutex);
    if (f) fclose(f);
    return 0;
}
bool ready(int h) { return h >= CUSTOM_BASE || texs.count(h) > 0; }
bool streaming() { static int on = !headSurf || ENVC("FNAF_STREAM"); return on; }
void want(const int* imgs, int n, bool urgent) {
    if (!streaming()) return;
    bool locked = false;
    for (int k = 0; k < n; k++) {
        int h = imgs[urgent ? n - 1 - k : k];   // urgent ones go to the front, first picture first
        if (h < 0 || h >= CUSTOM_BASE || texs.count(h)) continue;
        if (!stThread) { stMutex = SDL_CreateMutex(); stCond = SDL_CreateCond(); stThread = SDL_CreateThread(streamMain, "stream", nullptr); if (!stThread) return; }
        if (!locked) { SDL_LockMutex(stMutex); locked = true; }
        if (!stPending.insert(h).second) {
            if (!urgent) continue;
            auto it = std::find(stQueue.begin(), stQueue.end(), h);
            if (it == stQueue.end()) continue;   // already read
            stQueue.erase(it);
        }
        if (urgent) stQueue.push_front(h); else stQueue.push_back(h);
    }
    if (locked) { SDL_CondSignal(stCond); SDL_UnlockMutex(stMutex); }
}
size_t cached() { return texBytes; }
bool streamIdle() { if (!stThread) return true; SDL_LockMutex(stMutex); bool i = stPending.empty(); SDL_UnlockMutex(stMutex); return i; }
void streamPump(size_t maxBytes) {
    if (!stThread) return;
    size_t done = 0;
    while (done < maxBytes) {
        SDL_LockMutex(stMutex);
        if (stReady.empty()) { SDL_UnlockMutex(stMutex); break; }
        std::pair<int, std::vector<uint8_t>> e = std::move(stReady.front()); stReady.pop_front();
        stReadyBytes -= e.second.size(); stPending.erase(e.first);
        SDL_CondSignal(stCond); SDL_UnlockMutex(stMutex);
        if (!e.second.empty() && !texs.count(e.first)) { makeTex(e.first, e.second); done += e.second.size(); }
    }
}
static void streamStop() {
    if (!stThread) return;
    SDL_LockMutex(stMutex); stQuit = true; SDL_CondSignal(stCond); SDL_UnlockMutex(stMutex);
    SDL_WaitThread(stThread, nullptr); stThread = nullptr;
}
void streamClear() {   // a new frame: what is still queued belongs to the old one
    if (!stThread) return;
    SDL_LockMutex(stMutex); for (int h : stQueue) stPending.erase(h); stQueue.clear(); SDL_UnlockMutex(stMutex);
}

const uint8_t* maskOf(int h) {
    const ImgInfo* ii = info(h);
    if (h >= CUSTOM_BASE || !ii || ii->tf == 3) return nullptr;
    auto it = masks.find(h);
    if (it == masks.end()) { if (ENVC("FNAF_SYNCLOG")) LOG("mask t=%d %d %.0fKB\n", gRunTimer, h, ii->sz/1024.0); std::vector<uint8_t> b = blobOf(h); makeMask(h, *ii, b); it = masks.find(h); }
    return it->second.data();
}
bool alphaAt(int h, int px, int py) {
    if (h >= CUSTOM_BASE) return true;
    const ImgInfo* ii = info(h); if (!ii) return false;
    if (px < 0 || py < 0 || px >= ii->w || py >= ii->h) return false;
    if (ii->tf == 3) return true;
    auto it = masks.find(h);
    if (it == masks.end()) {
        std::vector<uint8_t> b = blobOf(h);
        if (ENVC("FNAF_SYNCLOG")) LOG("mask t=%d %d %.0fKB\n", gRunTimer, h, ii->sz/1024.0);
        makeMask(h, *ii, b); it = masks.find(h);
    }
    int tx = px * ii->tw / ii->w, ty = py * ii->th / ii->h;
    return it->second[(size_t)ty * ii->tw + tx] > 8;
}

// While a frame's textures load, show the game's own loading icon (the "clock" object's animation 12,
// which the office shows bottom-right as it starts) on black instead of a frozen/black screen.
static uint64_t loadT0 = 0, loadLast = 0;
static void applyView();
void image(int h, float x, float y, float sx, float sy, float angle, int opacity, uint32_t rgb, bool additive);
static void loadingTick() {
    if (headSurf || !gApp) return;
    uint64_t now = SDL_GetTicks64();
    if (now - loadT0 < 150 || now - loadLast < 60) return;
    loadLast = now;
    static std::vector<int> icon; static bool looked = false;
    if (!looked) {
        looked = true;
        for (auto& kv : gApp->ois) {
            OIDef* d = kv.second;
            if (!d || d->name != "clock" || !d->anims || d->anims->anims.size() <= 12 || !d->anims->anims[12]) continue;
            for (auto* dir : d->anims->anims[12]->dirs) if (dir && !dir->frames.empty()) { icon = dir->frames; break; }
            break;
        }
    }
    SDL_SetRenderTarget(ren, nullptr);
    SDL_RenderSetScale(ren, 1, 1); SDL_RenderSetViewport(ren, nullptr);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
    applyView();
    if (::gWorld && plat::optLoadIcon) {   // FNaF World: a small spinner in the bottom-right corner while pictures load
        int cx = AW - 40, cy = AH - 40, step = (int)(now / 90) % 8;
        for (int k = 0; k < 8; k++) {
            double a = k * M_PI / 4; int x = cx + (int)lround(cos(a) * 16), y = cy + (int)lround(sin(a) * 16);
            rect(x - 3, y - 3, 6, 6, 0xFFFFFF, ((k - step + 8) % 8) * 30 + 30);
        }
    } else if (!icon.empty() && plat::optLoadIcon) {
        int h = icon[(now / 150) % icon.size()];
        if (texs.count(h) || info(h)) image(h, 972, 739, 1, 1, 0, 255, 0xFFFFFF, false);
    }
    SDL_RenderPresent(ren);
}
static size_t preloadCap = (size_t)-1;
// FNaF World on the Vita: keep all textures inside the CDRAM pool. Past it, SDL gives every texture its own
// memory block, and FNaF World has thousands of small pictures: the system runs out and the GPU hangs.
void worldMemory() {
#ifdef __vita__
    TEX_BUDGET = 72u << 20;
    preloadCap = 32u << 20;
#else
    preloadCap = 40u << 20;
    if (ENVC("FNAF_VITAMEM")) TEX_BUDGET = 72u << 20;   // test the Vita budget on PC
#endif
}
void preload(const std::vector<int>& imgs) {
    loadT0 = SDL_GetTicks64(); loadLast = 0;
    if (pfThread) { while (!pfDone) { pump((size_t)-1); loadingTick(); SDL_Delay(1); } pfJoin(); pump((size_t)-1); }
    size_t total = 0;
    for (int h : imgs) { const ImgInfo* ii = info(h); if (ii) total += ii->sz; }
    LOG("frame images %d, %.1f MB\n", (int)imgs.size(), total / 1048576.0);
    uint64_t t0 = SDL_GetTicks64();
    size_t loaded = 0;
    std::vector<int> need; std::unordered_set<int> once;
    for (int h : imgs) {
        const ImgInfo* ii = info(h); if (!ii || h >= CUSTOM_BASE || texs.count(h) || !once.insert(h).second) continue;
        if (texBytes + loaded + ii->sz > TEX_BUDGET || loaded + ii->sz > preloadCap) break;
        need.push_back(h); loaded += ii->sz;
    }
    // in file order, neighbours in one read: hundreds of small reads take far longer than a few large ones
    std::sort(need.begin(), need.end(), [](int a, int b) { return info(a)->off < info(b)->off; });
    std::vector<uint8_t> chunk, one;
    for (size_t i = 0; i < need.size();) {
        const size_t from = info(need[i])->off; size_t to = from + info(need[i])->sz, j = i + 1;
        while (j < need.size() && info(need[j])->off <= to + (24u << 10) && info(need[j])->off + info(need[j])->sz - from <= (1u << 20)) { to = std::max(to, (size_t)info(need[j])->off + info(need[j])->sz); j++; }
        chunk.resize(to - from); slowIo(chunk.size());
        fseek(pak, (long)from, SEEK_SET);
        const size_t got = fread(chunk.data(), 1, chunk.size(), pak);
        for (; i < j; i++) {
            const ImgInfo* ii = info(need[i]); const size_t o = ii->off - from;
            if (o + ii->sz > got) continue;
            one.assign(chunk.begin() + o, chunk.begin() + o + ii->sz); makeTex(need[i], one);
        }
        loadingTick();
    }
    LOG("preloaded %.1f MB in %d ms (cache %.1f MB)\n", loaded / 1048576.0, (int)(SDL_GetTicks64() - t0), texBytes / 1048576.0);
}

// Options > Display Mode: FULL stretches 4:3 to the whole screen, the other mode keeps 4:3 with black borders
static bool letterbox = false;
static int VX = 0, VW = 960;
static void applyView() {
    SDL_RenderSetScale(ren, 1, 1);
    if (letterbox) { SDL_Rect v = {VX, 0, VW, SH}; SDL_RenderSetViewport(ren, &v); }
    else SDL_RenderSetViewport(ren, nullptr);
    SDL_RenderSetScale(ren, scx, scy);
}
void setLetterbox(bool on) {
    letterbox = on;
    VW = on ? (int)lroundf(SH * (float)AW / AH) : SW; VX = (SW - VW) / 2;
    scx = (float)VW / AW; scy = (float)SH / AH;
}
// screen pixel -> frame coordinates
void screenToGame(float px, float py, float& x, float& y) { x = (px - VX) * AW / VW; y = py * AH / SH; }
void touchToGame(float nx, float ny, float& x, float& y) { screenToGame(nx * SW, ny * SH, x, y); }
void viewSize(int& w, int& h) { w = VW; h = SH; }

static SDL_Texture* rt[2] = {nullptr, nullptr};
static int rtCur = -1;
static bool rtFailed = false;
void begin(int bg) {
    rtCur = -1;
    SDL_RenderSetScale(ren, 1, 1);
    SDL_RenderSetViewport(ren, nullptr);
    if (letterbox) SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    else SDL_SetRenderDrawColor(ren, (bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255);
    SDL_RenderClear(ren);
    applyView();
    if (letterbox) rect(0, 0, AW, AH, (uint32_t)bg, 255);
}
void end() {
    if (rtCur >= 0) {
        SDL_SetRenderTarget(ren, nullptr);
        applyView();
        SDL_RenderSetScale(ren, 1, 1);
        SDL_Rect src = {0, 0, VW, SH};
        SDL_RenderCopy(ren, rt[rtCur], &src, nullptr);
        SDL_RenderSetScale(ren, scx, scy);
        rtCur = -1;
    }
    if (!headSurf) SDL_RenderPresent(ren);
}
// Start capturing the frame into an offscreen texture (call right after begin when a warp will follow)
void beginCapture(int bg) {
    if (rtFailed) return;
    for (int i = 0; i < 2; i++) if (!rt[i]) {
        rt[i] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, SW, SH);
        if (!rt[i]) { rtFailed = true; LOG("render target failed: %s\n", SDL_GetError()); return; }
    }
    rtCur = 0;
    SDL_SetRenderTarget(ren, rt[0]);
    SDL_RenderSetScale(ren, scx, scy);
    SDL_SetRenderDrawColor(ren, (bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 255);
    SDL_RenderClear(ren);
}
// FNaF 3 office "panorama" warp (port of panorama_ext_frag.fsh, horizontal direction)
void panorama(float fB) {
    if (rtCur < 0) return;
    int src = rtCur, dst = 1 - rtCur;
    SDL_SetRenderTarget(ren, rt[dst]);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_SetTextureBlendMode(rt[src], SDL_BLENDMODE_NONE);
    const int strip = 4;
    for (int x = 0; x < VW; x += strip) {
        float sx = (x + strip * 0.5f) / VW;
        float fC = 1.0f + sinf(sx * 3.1415f) * fB - fB;
        SDL_Rect s = {x, (int)((1.0f - fC) * 0.5f * SH), strip, std::max(1, (int)(fC * SH))};
        SDL_Rect d = {x, 0, strip, SH};
        SDL_RenderCopy(ren, rt[src], &s, &d);
    }
    SDL_RenderSetScale(ren, scx, scy);
    rtCur = dst;
}

// The PC version's screen effects: every 4-pixel strip of the picture drawn so far is enlarged around its middle
void warp(int effect, int dir, float zoom, int waves, int pdir) {
    if (rtCur < 0) return;
    int src = rtCur, dst = 1 - rtCur;
    SDL_SetRenderTarget(ren, rt[dst]);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_SetTextureBlendMode(rt[src], SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(rt[src], SDL_ScaleModeLinear);
    const int len = dir ? SH : VW, across = dir ? VW : SH;
    const float D = dir ? (float)AW : (float)AH;   // the size that is stretched, in game pixels
    const float tw = (float)SW, th = (float)SH;
    // one mesh: neighbouring strips share their edge, so the picture bends without steps
    const int N = 160;
    static std::vector<SDL_Vertex> vx; static std::vector<int> ix; vx.resize((N + 1) * 2); ix.clear();
    for (int k = 0; k <= N; k++) {
        const float t = (float)k / N, p = t * len; float m = 1;
        if (effect == 0) m = D / std::max(1.0f, sinf(t * 3.14159f) * zoom + D - zoom);
        else if (effect == 1) m = 1 + zoom / D * (pdir ? 1 - t : t);
        else m = (sinf(t * waves * 6.28318f) * zoom + D + zoom) / D;
        m = std::min(m, 12.0f);
        // the part of the source that fills the screen across: corners stay inside it, so wide quads keep their proportions
        const float half = 0.5f / m, a0 = (0.5f - half) * across, a1 = (0.5f + half) * across;
        for (int e = 0; e < 2; e++) {
            SDL_Vertex& v = vx[k * 2 + e]; const float s = e ? a1 : a0, d = e ? (float)across : 0;
            v.color = {255, 255, 255, 255};
            v.position = dir ? SDL_FPoint{d, p} : SDL_FPoint{p, d};
            v.tex_coord = dir ? SDL_FPoint{s / tw, p / th} : SDL_FPoint{p / tw, s / th};
        }
        if (k) { const int q = k * 2; for (int i : {q - 2, q - 1, q, q - 1, q + 1, q}) ix.push_back(i); }
    }
    SDL_RenderGeometry(ren, rt[src], vx.data(), (int)vx.size(), ix.data(), (int)ix.size());
    SDL_RenderSetScale(ren, scx, scy);
    rtCur = dst;
}
void imageSnap(int h, float x, float y, int opacity, bool additive) {
    if (opacity <= 0) return;
    const ImgInfo* ii = info(h); if (!ii) return;
    SDL_Texture* t = tex(h); if (!t) return;
    float x0 = roundf((x - ii->hx) * scx) / scx, y0 = roundf((y - ii->hy) * scy) / scy;
    if (x - ii->hx > AW || y - ii->hy > AH || x - ii->hx + ii->w < 0 || y - ii->hy + ii->h < 0) return;
    float x1 = roundf((x - ii->hx + ii->w) * scx) / scx, y1 = roundf((y - ii->hy + ii->h) * scy) / scy;
    SDL_Rect s = {0, 0, ii->tw, ii->th}; SDL_FRect d = {x0 + 0.01f, y0 + 0.01f, x1 - x0 + 0.02f, y1 - y0 + 0.02f};
    SDL_SetTextureAlphaMod(t, (Uint8)std::min(255, opacity)); SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureBlendMode(t, additive ? SDL_BLENDMODE_ADD : (ii->tf == 3 && opacity >= 255) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    SDL_RenderCopyF(ren, t, &s, &d);
}

void image(int h, float x, float y, float sx, float sy, float angle, int opacity, uint32_t rgb, bool additive) {
    if (opacity <= 0 || sx == 0 || sy == 0) return;
    if (::gWorld && sx == 1 && sy == 1 && angle == 0 && rgb == 0xFFFFFF && h < CUSTOM_BASE) { imageSnap(h, x, y, opacity, additive); return; }
    const ImgInfo* ii = info(h); if (!ii) return;
    SDL_Texture* t = tex(h); if (!t) return;
    float asx = fabsf(sx), asy = fabsf(sy);
    SDL_FRect d; d.w = ii->w * asx; d.h = ii->h * asy;
    float hx = ii->hx * asx, hy = ii->hy * asy;
    int flip = 0;
    if (sx < 0) { flip |= SDL_FLIP_HORIZONTAL; hx = d.w - hx; }
    if (sy < 0) { flip |= SDL_FLIP_VERTICAL; hy = d.h - hy; }
    d.x = x - hx; d.y = y - hy;
    if (angle == 0 && (d.x > AW || d.y > AH || d.x + d.w < 0 || d.y + d.h < 0)) return;
    SDL_Rect s = {0, 0, ii->tw, ii->th};
    SDL_SetTextureAlphaMod(t, (Uint8)std::min(255, opacity));
    SDL_SetTextureColorMod(t, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    if (additive) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
    else SDL_SetTextureBlendMode(t, (ii->tf == 3 && opacity >= 255) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    if (angle != 0 || flip) {
        SDL_FPoint c = {hx, hy};
        SDL_RenderCopyExF(ren, t, &s, &d, -angle, &c, (SDL_RendererFlip)flip);
    } else SDL_RenderCopyF(ren, t, &s, &d);
}

void clip(int x, int y, int w, int h) { SDL_Rect r = {x, y, w, h}; SDL_RenderSetClipRect(ren, &r); }
void noclip() { SDL_RenderSetClipRect(ren, nullptr); }
void rect(int x, int y, int w, int h, uint32_t rgb, int opacity) {
    SDL_SetRenderDrawBlendMode(ren, opacity < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, (Uint8)opacity);
    SDL_FRect r = {(float)x, (float)y, (float)w, (float)h};
    SDL_RenderFillRectF(ren, &r);
}

// ---- fonts
struct TTF { std::vector<uint8_t> data; stbtt_fontinfo info; bool ok = false; };
static TTF ttfs[7];   // 0 sans, 1 sans bold, 2 mono, 3 mono bold, 4-6 CJK fallback (JP, KR, SC) for subtitles
static TTF& ttf(int k) {
    static const char* files[7] = {"fonts/DejaVuSans.ttf", "fonts/DejaVuSans-Bold.ttf", "fonts/DejaVuSansMono.ttf", "fonts/DejaVuSansMono-Bold.ttf",
                                   "fonts/NotoSansCJKJP-subtitles.otf", "fonts/NotoSansCJKKR-subtitles.otf", "fonts/NotoSansCJKSC-subtitles.otf"};
    TTF& t = ttfs[k];
    if (!t.ok && t.data.empty()) {
        t.data = readFile(font_path(files[k]));
        if (!t.data.empty() && stbtt_InitFont(&t.info, t.data.data(), 0)) t.ok = true;
        else LOG("font load fail %s\n", files[k]);
    }
    return t;
}
static void fontFor(int font, int& k, float& px) {
    k = 0; px = font == -1 ? 34.f : 16.f;
    if (font <= -100) { int v = -font - 100; px = (float)(v >> 1); k = v & 1; return; }
    if (fontDefs) {
        auto it = fontDefs->find(font);
        if (it != fontDefs->end()) {
            px = (float)it->second.height;
            bool bold = it->second.weight >= 600;
            std::string f = lower(it->second.face);
            bool mono = f.find("consolas") != std::string::npos || f.find("computers") != std::string::npos || f.find("courier") != std::string::npos;
            k = (mono ? 2 : 0) + (bold ? 1 : 0);
        }
    }
}
static std::vector<uint32_t> utf8cps(const std::string& s) {
    std::vector<uint32_t> v;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 31; n = 2; } else if ((c >> 4) == 14) { cp = c & 15; n = 3; } else { cp = c & 7; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | (s[i + k] & 63);
        v.push_back(cp); i += n;
    }
    return v;
}
struct Line { std::vector<uint32_t> cps; float w; };
// glyphs the main font lacks (Japanese, Korean, Chinese) come from a CJK font; which one depends on the text's script
static int cjkPref = 6;
static void detectCJK(const std::string& s) {
    for (uint32_t cp : utf8cps(s)) {
        if ((cp >= 0x3040 && cp < 0x3100) || (cp >= 0x31F0 && cp < 0x3200)) { cjkPref = 4; return; }        // kana -> Japanese
        if ((cp >= 0xAC00 && cp < 0xD7B0) || (cp >= 0x1100 && cp < 0x1200) || (cp >= 0x3130 && cp < 0x3190)) { cjkPref = 5; return; }   // hangul -> Korean
    }
}
static TTF& pick(TTF& t, uint32_t cp, float& scale) {
    if (cp < 0x2000 || stbtt_FindGlyphIndex(&t.info, (int)cp)) return t;
    for (int i = 0; i < 3; i++) {
        TTF& c = ttf(i == 0 ? cjkPref : (i == 1 ? (cjkPref == 4 ? 6 : 4) : (cjkPref == 5 ? 6 : 5)));
        if (c.ok && stbtt_FindGlyphIndex(&c.info, (int)cp)) {
            scale = scale / stbtt_ScaleForMappingEmToPixels(&t.info, 1.f) * stbtt_ScaleForMappingEmToPixels(&c.info, 1.f);
            return c;
        }
    }
    return t;
}
static float advance(TTF& t0, float scale, uint32_t cp, uint32_t next) {
    float sc = scale; TTF& t = pick(t0, cp, sc);
    int adv, lsb; stbtt_GetCodepointHMetrics(&t.info, cp, &adv, &lsb);
    float a = adv * sc;
    if (next && &t == &t0) a += stbtt_GetCodepointKernAdvance(&t.info, cp, next) * sc;
    return a;
}
static std::vector<Line> layout(TTF& t, float scale, const std::string& s, int maxW) {
    std::vector<Line> lines;
    auto cps = utf8cps(s);
    Line cur; cur.w = 0;
    size_t lastSpace = (size_t)-1; float wAtSpace = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        uint32_t cp = cps[i];
        if (cp == '\r') continue;
        if (cp == '\n') { lines.push_back(cur); cur = Line(); cur.w = 0; lastSpace = (size_t)-1; continue; }
        float a = advance(t, scale, cp, i + 1 < cps.size() ? cps[i + 1] : 0);
        if (maxW > 0 && cur.w + a > maxW && !cur.cps.empty()) {
            if (lastSpace != (size_t)-1 && lastSpace < cur.cps.size()) {
                Line nl; nl.cps.assign(cur.cps.begin() + lastSpace + 1, cur.cps.end());
                nl.w = cur.w - wAtSpace;
                cur.cps.resize(lastSpace); cur.w = wAtSpace - advance(t, scale, ' ', 0);
                lines.push_back(cur); cur = nl;
            } else { lines.push_back(cur); cur = Line(); cur.w = 0; }
            lastSpace = (size_t)-1;
        }
        if (cp == ' ') { lastSpace = cur.cps.size(); wAtSpace = cur.w + a; }
        cur.cps.push_back(cp); cur.w += a;
    }
    lines.push_back(cur);
    return lines;
}
struct TextTex { SDL_Texture* t; int w, h; uint64_t used; };
static std::unordered_map<std::string, TextTex> textCache;
static uint64_t textClock = 0;

static void renderLines(TTF& t, float px, std::vector<Line>& lines, std::vector<uint8_t>& buf, int W, int H, int flags, int lineH, float asc) {
    float scale = stbtt_ScaleForMappingEmToPixels(&t.info, px);
    int totalH = (int)lines.size() * lineH;
    int y0 = 0;
    if (flags & 4) y0 = (H - totalH) / 2; else if (flags & 8) y0 = H - totalH;
    for (size_t li = 0; li < lines.size(); li++) {
        Line& L = lines[li];
        float x = 0;
        if (flags & 1) x = (W - L.w) / 2; else if (flags & 2) x = W - L.w;
        int base = y0 + (int)(li * lineH + asc);
        for (size_t i = 0; i < L.cps.size(); i++) {
            uint32_t cp = L.cps[i];
            float gs = scale; TTF& gf = pick(t, cp, gs);
            int x0, yy0, x1, yy1;
            stbtt_GetCodepointBitmapBox(&gf.info, cp, gs, gs, &x0, &yy0, &x1, &yy1);
            int gw = x1 - x0, gh = yy1 - yy0;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> g((size_t)gw * gh);
                stbtt_MakeCodepointBitmap(&gf.info, g.data(), gw, gh, gw, gs, gs, cp);
                int ox = (int)lroundf(x) + x0, oy = base + yy0;
                for (int yy = 0; yy < gh; yy++) for (int xx = 0; xx < gw; xx++) {
                    int X = ox + xx, Y = oy + yy;
                    if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                    uint8_t& d = buf[(size_t)Y * W + X];
                    d = std::max(d, g[(size_t)yy * gw + xx]);
                }
            }
            x += advance(t, scale, cp, i + 1 < L.cps.size() ? L.cps[i + 1] : 0);
        }
    }
}

void measureSized(int size, bool bold, const std::string& s, int maxW, int& w, int& h) {
    TTF& t = ttf(bold ? 1 : 0); w = h = 0; if (!t.ok) return;
    detectCJK(s);
    float scale = stbtt_ScaleForMappingEmToPixels(&t.info, (float)size);
    auto lines = layout(t, scale, s, maxW);
    int asc, desc, gap; stbtt_GetFontVMetrics(&t.info, &asc, &desc, &gap);
    int lineH = (int)ceilf((asc - desc + gap) * scale);
    float mw = 0; for (auto& l : lines) mw = std::max(mw, l.w);
    w = (int)ceilf(mw); h = lineH * (int)lines.size();
}
void measure(int font, const std::string& s, int& w, int& h) {
    int k; float px; fontFor(font, k, px);
    measureSized((int)px, k & 1, s, 0, w, h);
}

void text(int font, const std::string& s, int x, int y, int w, int h, uint32_t rgb, int flags, int opacity) {
    if (s.empty() || opacity <= 0) return;
    int k; float px; fontFor(font, k, px);
    TTF& t = ttf(k); if (!t.ok) return;
    if (w <= 0) w = 2048; if (h <= 0) h = (int)px * 2;
    char keyb[64]; snprintf(keyb, sizeof keyb, "%d|%d|%d|%d|", font, w, h, flags);
    std::string key = keyb + s;
    auto it = textCache.find(key);
    if (it == textCache.end()) {
        if (textCache.size() > 96) {
            auto oldest = textCache.begin();
            for (auto i2 = textCache.begin(); i2 != textCache.end(); ++i2) if (i2->second.used < oldest->second.used) oldest = i2;
            SDL_DestroyTexture(oldest->second.t); textCache.erase(oldest);
        }
        detectCJK(s);
        float scale = stbtt_ScaleForMappingEmToPixels(&t.info, px);
        int asc, desc, gap; stbtt_GetFontVMetrics(&t.info, &asc, &desc, &gap);
        int lineH = (int)ceilf((asc - desc + gap) * scale);
        auto lines = layout(t, scale, s, w);
        std::vector<uint8_t> a((size_t)w * h, 0);
        renderLines(t, px, lines, a, w, h, flags, lineH, asc * scale);
        std::vector<uint32_t> rgba((size_t)w * h);
        for (size_t i = 0; i < a.size(); i++) rgba[i] = 0x00FFFFFFu | ((uint32_t)a[i] << 24);
        SDL_Texture* tt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!tt) return;
        SDL_UpdateTexture(tt, nullptr, rgba.data(), w * 4);
        SDL_SetTextureBlendMode(tt, SDL_BLENDMODE_BLEND);
        it = textCache.emplace(key, TextTex{tt, w, h, 0}).first;
    }
    it->second.used = ++textClock;
    SDL_SetTextureColorMod(it->second.t, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    SDL_SetTextureAlphaMod(it->second.t, (Uint8)opacity);
    SDL_FRect d = {(float)x, (float)y, (float)it->second.w, (float)it->second.h};
    SDL_RenderCopyF(ren, it->second.t, nullptr, &d);
}

void screenshot(const char* path) {
    int w = SW, h = SH;
    std::vector<uint8_t> px((size_t)w * h * 4);
    SDL_RenderSetScale(ren, 1, 1);
    SDL_RenderSetViewport(ren, nullptr);
    SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4);
    applyView();
    stbi_write_png(path, w, h, 4, px.data(), w * 4);
}
void setPerspective(bool, float) {}
}  // namespace gfx

// ------------------------------------------------------------ audio
namespace snd {
static SDL_AudioDeviceID dev = 0;
static const int NCH = 48;
static const int OUT_RATE = 44100;
typedef std::shared_ptr<std::vector<uint8_t>> Data;
struct Sample { Data ogg; int rate = 0, channels = 0; bool ok = false, pc = false, big = false; uint32_t used = 0; };
static std::vector<Sample> samples;
struct Chan {
    int sound = -1; stb_vorbis* v = nullptr; int loops = 1; int vol = 100; bool paused = false;
    int rate = 44100, nch = 1; short buf[4096]; int bufN = 0, bufPos = 0; uint32_t frac = 0; int64_t played = 0;
    int asked = -1;          // the number the game asked for (a PC track can stand in for it)
    int prio = -1;           // 1 uninterruptible, 0 plain, -1 no rule
    bool waiting = false;    // the sound thread is still opening it
    uint32_t gen = 0; Data data;
    bool busy() const { return v != nullptr || waiting; }
};
static Chan ch[NCH];
static int mainVol = 100;
static std::vector<int> pendingStops;

static void closeChan(Chan& c) { if (c.v) { stb_vorbis_close(c.v); c.v = nullptr; } c.data.reset(); c.waiting = false; c.gen++; c.sound = c.asked = -1; c.prio = -1; c.bufN = c.bufPos = 0; }

static bool refill(Chan& c) {
    int n = stb_vorbis_get_samples_short_interleaved(c.v, c.nch, c.buf, 4096);
    if (n <= 0) {
        if (c.loops == 0 || c.loops > 1) {
            if (c.loops > 1) c.loops--;
            stb_vorbis_seek_start(c.v);
            n = stb_vorbis_get_samples_short_interleaved(c.v, c.nch, c.buf, 4096);
            if (n <= 0) return false;
            c.played = 0;
        } else return false;
    }
    c.bufN = n; c.bufPos = 0;
    return true;
}

static void mix(void*, Uint8* stream, int len) {
    int frames = len / 4;
    static std::vector<int> acc; acc.assign(frames * 2, 0);
    for (int i = 0; i < NCH; i++) {
        Chan& c = ch[i];
        if (!c.v || c.paused) continue;
        int vol = c.vol * mainVol / 100;
        uint32_t step = (uint32_t)(((uint64_t)c.rate << 16) / OUT_RATE);
        bool alive = true;
        for (int f = 0; f < frames; f++) {
            if (c.bufPos >= c.bufN) { if (!refill(c)) { alive = false; break; } }
            int l, r;
            if (c.nch >= 2) { l = c.buf[c.bufPos * 2]; r = c.buf[c.bufPos * 2 + 1]; }
            else { l = r = c.buf[c.bufPos]; }
            acc[f * 2] += l * vol / 100; acc[f * 2 + 1] += r * vol / 100;
            c.frac += step;
            int adv = c.frac >> 16; c.frac &= 0xFFFF;
            c.bufPos += adv; c.played += adv;
        }
        if (!alive) closeChan(c);
    }
    int16_t* out = (int16_t*)stream;
    for (int i = 0; i < frames * 2; i++) { int v = acc[i]; out[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v)); }
}

static void loadSamples(); static void openerStart(); static void openerStop();
bool init() {
    SDL_AudioSpec want = {}, have = {};
    want.freq = OUT_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = mix;
    dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) { LOG("audio open failed: %s\n", SDL_GetError()); }
    loadSamples();
    if (dev) { openerStart(); SDL_PauseAudioDevice(dev, 0); }
    return true;
}
void initSilent() { loadSamples(); }
void advance(int ms) {
    int frames = OUT_RATE * ms / 1000;
    std::vector<uint8_t> tmp(frames * 4);
    mix(nullptr, tmp.data(), (int)tmp.size());
}
// The Android data has sounds 0-294 (Update 2 uses the last ones). pNNNN.ogg: full-length PC music and PC-only sounds.
static const int NSOUND = 320;
static bool gHavePcMusic = false;
static const size_t BIG = 150u << 10;   // long tracks stay on the memory card until they are played
static std::string sampleFile(int i, bool pc) { char n[64]; snprintf(n, sizeof n, "snd/%c%04d.ogg", pc ? 'p' : 's', i); return data_path(n); }
static bool probe(Sample& sm) {
    if (!sm.ogg || sm.ogg->empty()) return false;
    int err; stb_vorbis* v = stb_vorbis_open_memory(sm.ogg->data(), (int)sm.ogg->size(), &err, nullptr);
    if (!v) return false;
    stb_vorbis_info inf = stb_vorbis_get_info(v); sm.rate = inf.sample_rate; sm.channels = inf.channels; stb_vorbis_close(v);
    return true;
}
static void loadSample(int i, bool pc) {
    Sample& sm = samples[i]; sm = Sample(); sm.pc = pc;
    FILE* f = fopen(sampleFile(i, pc).c_str(), "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    sm.big = n > BIG;
    if (sm.big) { sm.ok = true; fclose(f); return; }
    sm.ogg = std::make_shared<std::vector<uint8_t>>(n);
    if (fread(sm.ogg->data(), 1, n, f) != n) sm.ogg->clear();
    fclose(f);
    sm.ok = probe(sm);
}
static std::vector<char> hasPc, hasAndroid;
static void loadSamples() {
    samples.resize(NSOUND); hasPc.assign(NSOUND, 0); hasAndroid.assign(NSOUND, 0);
    for (int i = 0; i < NSOUND; i++) {
        for (int pc = 0; pc < 2; pc++) if (FILE* f = fopen(sampleFile(i, pc).c_str(), "rb")) { fclose(f); (pc ? hasPc : hasAndroid)[i] = 1; }
        if (!hasPc[i] && !hasAndroid[i]) continue;
        if (hasPc[i] && hasAndroid[i]) gHavePcMusic = true;
        loadSample(i, hasPc[i] && (plat::optPcMus || !hasAndroid[i]));
    }
}
bool havePcMusic() { return gHavePcMusic; }

// Opening a sound (reading a long track, building the decoder's tables) takes several milliseconds on the console:
// a thread does it, so starting an attack or changing the music never holds up the picture.
static SDL_mutex* smpMutex = nullptr;   // guards Sample::ogg of the long tracks
static uint32_t useTick = 0;
static Data dataOf(int sound, bool& pc) {
    if (smpMutex) SDL_LockMutex(smpMutex);
    Sample& sm = samples[sound]; Data d = sm.ogg; pc = sm.pc; sm.used = ++useTick;
    if (smpMutex) SDL_UnlockMutex(smpMutex);
    return d;
}
static Data readBig(int sound, bool pc) {
    std::vector<uint8_t> raw = readFile(sampleFile(sound, pc)); if (raw.empty()) return nullptr;
    Data d = std::make_shared<std::vector<uint8_t>>(std::move(raw));
    if (smpMutex) SDL_LockMutex(smpMutex);
    size_t kept = 0; for (auto& q : samples) if (q.big && q.ogg) kept += q.ogg->size();
    while (kept + d->size() > (5u << 20)) {   // keep the last few (map music, battle music, victory)
        Sample* old = nullptr; for (auto& q : samples) if (q.big && q.ogg && (!old || q.used < old->used)) old = &q;
        if (!old) break;
        kept -= old->ogg->size(); old->ogg.reset();
    }
    if (samples[sound].pc == pc) samples[sound].ogg = d;
    if (smpMutex) SDL_UnlockMutex(smpMutex);
    return d;
}
struct Job { int c, sound; uint32_t gen; };
static SDL_Thread* opThread = nullptr; static SDL_mutex* opMutex = nullptr; static SDL_cond* opCond = nullptr;
static std::deque<Job> opJobs; static bool opQuit = false;
static void openNow(const Job& j) {
    bool pc = false; Data d = dataOf(j.sound, pc);
    if (!d) d = readBig(j.sound, pc);
    int err; stb_vorbis* v = d ? stb_vorbis_open_memory(d->data(), (int)d->size(), &err, nullptr) : nullptr;
    stb_vorbis_info inf = {}; if (v) inf = stb_vorbis_get_info(v);
    SDL_LockAudioDevice(dev);
    Chan& c = ch[j.c];
    const bool mine = c.waiting && c.gen == j.gen;   // stopped or replaced meanwhile?
    if (mine) {
        if (v) { c.v = v; c.data = d; c.rate = inf.sample_rate; c.nch = inf.channels; c.waiting = false; }
        else closeChan(c);
    }
    SDL_UnlockAudioDevice(dev);
    if (v && !mine) stb_vorbis_close(v);
}
static int openerMain(void*) {
    SDL_LockMutex(opMutex);
    while (!opQuit) {
        if (opJobs.empty()) { SDL_CondWait(opCond, opMutex); continue; }
        Job j = opJobs.front(); opJobs.pop_front();
        SDL_UnlockMutex(opMutex); openNow(j); SDL_LockMutex(opMutex);
    }
    SDL_UnlockMutex(opMutex);
    return 0;
}
static void openerStart() {
    opMutex = SDL_CreateMutex(); opCond = SDL_CreateCond(); smpMutex = SDL_CreateMutex();
    opThread = SDL_CreateThread(openerMain, "sounds", nullptr);
}
static void openerStop() {
    if (!opThread) return;
    SDL_LockMutex(opMutex); opQuit = true; SDL_CondSignal(opCond); SDL_UnlockMutex(opMutex);
    SDL_WaitThread(opThread, nullptr); opThread = nullptr;
}
void shutdown() { openerStop(); if (dev) SDL_CloseAudioDevice(dev); }

// ---- sounds the Android version replaced with others or left out. The events get numbers from 1000 up (see pcSounds
// in run.cpp); with PC MUSIC on and the PC files there, the PC sound plays, else what Android has (-1: nothing).
struct Swap { int android, pc; };
static std::vector<Swap> swaps;
int swapSound(int android, int pc) {
    for (size_t i = 0; i < swaps.size(); i++) if (swaps[i].android == android && swaps[i].pc == pc) return 1000 + (int)i;
    swaps.push_back({android, pc}); return 1000 + (int)swaps.size() - 1;
}
static int resolve(int s) {
    if (s < 1000 || s - 1000 >= (int)swaps.size()) return s;
    const Swap& w = swaps[s - 1000];
    return plat::optPcMus && w.pc < NSOUND && hasPc[w.pc] ? w.pc : w.android;
}
void play(int sound, int channel, int loops, int volume, int prio) {
    const int asked = sound; sound = resolve(sound);
    if (sound < 0 && asked >= 1000) return;
    if (sound < 0 || sound >= (int)samples.size() || !samples[sound].ok) { LOG("missing sound %d\n", sound); return; }
    // an uninterruptible sound plays to its end unless another uninterruptible one takes the channel
    if (prio == 0 && channel >= 0 && channel < 32 && ch[channel].prio == 1 && ch[channel].busy() && ch[channel].loops == 1) return;
    if (ENVC("FNAF_SNDLOG")) LOG("snd play %d ch %d\n", sound, channel);
    SDL_LockAudioDevice(dev);
    if (channel < 0 || channel >= 32) {
        channel = -1;
        for (int i = 32; i < NCH; i++) if (!ch[i].busy()) { channel = i; break; }
        if (channel < 0) channel = 32;
        ch[channel].vol = 100;
    }
    Chan& c = ch[channel];
    closeChan(c);
    c.sound = sound; c.asked = asked; c.loops = loops; c.paused = false; c.prio = prio;
    c.frac = 0; c.played = 0; c.waiting = true;
    if (volume >= 0) c.vol = volume;
    Job j = {channel, sound, c.gen};
    SDL_UnlockAudioDevice(dev);
    if (opThread) { SDL_LockMutex(opMutex); opJobs.push_back(j); SDL_CondSignal(opCond); SDL_UnlockMutex(opMutex); }
    else openNow(j);
}
void switchPcMusic() {   // what is playing starts again with the other version of the track
    struct Again { int c, asked, loops, prio; bool paused; }; std::vector<Again> again;
    SDL_LockAudioDevice(dev);
    for (int c = 0; c < NCH; c++) if (ch[c].busy() && (ch[c].asked >= 1000 || (hasPc[ch[c].sound] && hasAndroid[ch[c].sound]))) { again.push_back({c, ch[c].asked, ch[c].loops, ch[c].prio, ch[c].paused}); closeChan(ch[c]); }
    SDL_UnlockAudioDevice(dev);
    if (smpMutex) SDL_LockMutex(smpMutex);
    for (int i = 0; i < NSOUND; i++) if (hasPc[i] && hasAndroid[i] && samples[i].pc != (plat::optPcMus != 0)) loadSample(i, plat::optPcMus != 0);
    if (smpMutex) SDL_UnlockMutex(smpMutex);
    for (auto& a : again) { play(a.asked, a.c, a.loops, -1, a.prio); if (a.paused) pauseChannel(a.c, true); }
}
void stopSound(int sound) { SDL_LockAudioDevice(dev); for (auto& c : ch) if (c.sound == sound || c.asked == sound) closeChan(c); SDL_UnlockAudioDevice(dev); }
void stopChannel(int i) { if (i < 0 || i >= NCH) return; if (ENVC("FNAF_SNDLOG")) LOG("snd stop ch %d\n", i); SDL_LockAudioDevice(dev); closeChan(ch[i]); SDL_UnlockAudioDevice(dev); }
void stopAll() { if (ENVC("FNAF_SNDLOG")) LOG("snd stopAll\n"); SDL_LockAudioDevice(dev); for (auto& c : ch) closeChan(c); SDL_UnlockAudioDevice(dev); }
// FNaF World changes music with "stop all sounds": only the looping ones stop, so jingles and clicks can finish
void stopLoops() { SDL_LockAudioDevice(dev); for (auto& c : ch) if (c.loops != 1) closeChan(c); SDL_UnlockAudioDevice(dev); }
void setChannelVolume(int i, int v) { if (i < 0 || i >= NCH) return; ch[i].vol = std::max(0, std::min(100, v)); }
void setMainVolume(int v) { mainVol = std::max(0, std::min(100, v)); }
bool channelPlaying(int i) { if (i < 0 || i >= NCH) return false; return ch[i].busy() && !ch[i].paused; }
bool channelPaused(int i) { if (i < 0 || i >= NCH) return false; return ch[i].busy() && ch[i].paused; }
void pauseChannel(int i, bool p) { if (i < 0 || i >= NCH) return; ch[i].paused = p; }
void pauseAll(bool p) { for (auto& c : ch) c.paused = p; }
void pauseDevice(bool p) { if (dev) SDL_PauseAudioDevice(dev, p ? 1 : 0); }   // pause menu: freeze every sound as it is
int channelPos(int i) { if (i < 0 || i >= NCH || !ch[i].v) return 0; return (int)(ch[i].played * 1000 / std::max(1, ch[i].rate)); }
int channelSound(int i) { if (i < 0 || i >= NCH) return -1; return ch[i].sound; }
bool soundPlaying(int s) { for (auto& c : ch) if ((c.sound == s || c.asked == s) && c.busy()) return true; return false; }
}  // namespace snd

// ------------------------------------------------------------ input
namespace plat {
static std::vector<Touch> tch;
static std::vector<int> newT, endT;
bool crouch = false, spaceManual = false, fireHeld = false;
static bool tapAny = false;   // party select: every new touch is a tap, also while another finger rests on the screen
static int mx = 0, my = 0; static bool mdown = false, mclick = false, quitReq = false;
static bool vk[256];
static SDL_GameController* pad = nullptr;
struct PadState; extern float curX, curY; extern bool cursorMode;
struct PadState { bool up = 0, down = 0, left = 0, right = 0, cross = 0, circle = 0, square = 0, triangle = 0, l1 = 0, r1 = 0, start = 0, select = 0; };
PadState pad_, prevPad;
float curX = 512, curY = 384; bool cursorMode = false;

// ---- button mapping (Options > Button Mapping). Physical buttons: 0 cross, 1 circle, 2 square, 3 triangle, 4 L, 5 R, 6 Select, -1 none
enum { A_CAMS, A_PANEL, A_LOOKL, A_LOOKR, A_MUTE, A_PLAY, A_MAP, A_CAMCLOSE, A_CONFIRM, A_PCLOSE, A_FIRE1, A_FIRE2, A_CURSOR, A_SECRET, A_COUNT };
const int kClassic[A_COUNT] = {1, 0, 4, 5, 2, 0, 3, 1, 0, 1, 0, 1, 5, 2};
bool cursorAllowed = true;        // the right-stick cursor is off in the office (everything there is on buttons)
const char* kActName[A_COUNT] = {
    "Office: open cameras", "Office: system restart panel", "Office: look left", "Office: look right", "Mute call",
    "Cameras: Play Audio / seal vent", "Cameras: map toggle", "Cameras: close", "Panel: confirm", "Panel: close",
    "Minigames: action 1", "Minigames: action 2", "Cursor tap (with right stick, not in office)",
    "Secrets (hidden minigames)"};
const char* kBtnName[7] = {"\u2715", "\u25CB", "\u25A1", "\u25B3", "L", "R", "SELECT"};
int bindPreset = 0;               // 0 classic, 1 custom
int bindCustom[A_COUNT];
// Extra Options (things the Android release doesn't have): camera arrows follow the map (1) or cycle (0),
// right-stick cursor, menu blips, title-screen credit, loading icon
#ifdef VITA_OPTIONS_LOCKED
int optCamMap = 1, optStick = 1, optMenuSnd = 1, optCredit = 1, optLoadIcon = 1, optCRT = 0, optPcAnim = 1, optAuto = 0, optSkip = 1, optFast = 0, optHpBar = 0, optHideStick = 0, optFps = 0, optPcFx = 1, optPcIntro = 1, optPcEnd = 1, optPcText = 1, optPcMus = 1, optPcPlat = 1;
#else
int optCamMap = 1, optStick = 1, optMenuSnd = 1, optCredit = 1, optLoadIcon = 1, optCRT = 0, optPcAnim = 1, optAuto = 0, optSkip = 1, optFast = 0, optHpBar = 1, optHideStick = 0, optFps = 0, optPcFx = 1, optPcIntro = 1, optPcEnd = 1, optPcText = 1, optPcMus = 1, optPcPlat = 1;
#endif
static bool physBtn(const PadState& p, int b) {
    switch (b) { case 0: return p.cross; case 1: return p.circle; case 2: return p.square; case 3: return p.triangle;
                 case 4: return p.l1; case 5: return p.r1; case 6: return p.select; default: return false; }
}
int bindOf(int a) { return bindPreset ? bindCustom[a] : kClassic[a]; }
bool actHeld(int a) { return physBtn(pad_, bindOf(a)); }
bool actPressed(int a) { int b = bindOf(a); return physBtn(pad_, b) && !physBtn(prevPad, b); }
std::string bindFile();
void loadBindings() {
    memcpy(bindCustom, kClassic, sizeof bindCustom);
    FILE* f = fopen(bindFile().c_str(), "r"); if (!f) return;
    int p = 0; if (fscanf(f, "preset %d", &p) == 1) bindPreset = p ? 1 : 0;
    for (int i = 0; i < A_COUNT; i++) { int b; if (fscanf(f, " %d", &b) != 1) break; bindCustom[i] = (b >= -1 && b < 7) ? b : kClassic[i]; }
    int e[19];
    int n = fscanf(f, " extra %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &e[0], &e[1], &e[2], &e[3], &e[4], &e[5], &e[6], &e[7], &e[8], &e[9], &e[10], &e[11], &e[12], &e[13], &e[14], &e[15], &e[16], &e[17], &e[18]);
    if (n >= 5) { optCamMap = !!e[0]; optStick = !!e[1]; optMenuSnd = !!e[2]; optCredit = !!e[3]; optLoadIcon = !!e[4]; }
    if (n >= 6) optCRT = !!e[5];
    if (n >= 7) optPcAnim = !!e[6];
    if (n >= 8) optAuto = !!e[7];
    if (n >= 9) optSkip = !!e[8];
    if (n >= 10) optFast = !!e[9];
    if (n >= 11) optHpBar = !!e[10];
    if (n >= 12) optHideStick = !!e[11];
    if (n >= 13) optFps = !!e[12];
    if (n >= 14) optPcFx = !!e[13];
    if (n >= 19) { optPcIntro = std::min(2, std::max(0, e[14])); optPcEnd = !!e[15]; optPcText = !!e[16]; optPcMus = !!e[17]; optPcPlat = !!e[18]; }
#ifdef VITA_OPTIONS_LOCKED
    optAuto = 0; optFast = 0; optHpBar = 0; optSkip = 1; optLoadIcon = 1; optCredit = 1;
#endif
    fclose(f);
}
void saveBindings() {
    FILE* f = fopen(bindFile().c_str(), "w"); if (!f) return;
    fprintf(f, "preset %d\n", bindPreset);
    for (int i = 0; i < A_COUNT; i++) fprintf(f, "%d ", bindCustom[i]);
    fprintf(f, "\nextra %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", optCamMap, optStick, optMenuSnd, optCredit, optLoadIcon, optCRT, optPcAnim, optAuto, optSkip, optFast, optHpBar, optHideStick, optFps, optPcFx, optPcIntro, optPcEnd, optPcText, optPcMus, optPcPlat); fclose(f);
}
static int AW = 1024, AH = 768;
const std::vector<Touch>& touches() { return tch; }
std::vector<int>& newTouches() { return newT; }
std::vector<int>& endedTouches() { return endT; }
int mouseX() { return mx; }
int mouseY() { return my; }
bool mouseDown() { return mdown; }
bool mouseClicked() { bool c = mclick; return c; }
void consumeClick() { mclick = false; newT.clear(); }   // the extra (skipped-frame) logic steps must not see a tap twice
bool keyDown(int k) { return k >= 0 && k < 256 && vk[k]; }
bool keyPressed(int k) { return false; }
bool quitRequested() { return quitReq; }
void vibrate(int ms) { if (pad && ms > 0) SDL_GameControllerRumble(pad, 0xC000, 0xC000, (Uint32)std::min(ms, 2000)); }   // PS TV controllers; no motor on the handheld

std::map<int, std::pair<float, float>> lastPos;
struct Box { float x0, y0, x1, y1; };
static std::vector<Box> deadZones, liveZones;   // hidden joystick: fingers do not reach it, except through what is drawn there
static void touchDown(int id, float x, float y) {
    if (id >= 0) {
        auto in = [&](const std::vector<Box>& v) { for (auto& b : v) if (x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1) return true; return false; };
        if (in(deadZones) && !in(liveZones)) return;
    }
    for (auto& t : tch) if (t.id == id) return;
    lastPos[id] = {x, y};
    tch.push_back({id, x, y, true}); newT.push_back(id);
    if (tch.size() == 1 || tapAny) { mx = (int)x; my = (int)y; mdown = true; mclick = true; }
}
static void touchMove(int id, float x, float y) {
    lastPos[id] = {x, y};
    for (size_t i = 0; i < tch.size(); i++) if (tch[i].id == id) { tch[i].x = x; tch[i].y = y; if (i == 0) { mx = (int)x; my = (int)y; } }
}
static void touchUp(int id) {
    for (size_t i = 0; i < tch.size(); i++) if (tch[i].id == id) {
        tch.erase(tch.begin() + i); endT.push_back(id);
        if (i == 0) mdown = !tch.empty();
        break;
    }
}

// scripted input for headless testing: lines "ms tap x y" / "ms down x y" / "ms up" / "ms key vk 0/1" / "ms shot file"
struct ScriptEv { int t; std::string cmd; int a, b; std::string s; };
static std::vector<ScriptEv> script; static size_t scriptPos = 0;
void loadScript(const char* p) {
    FILE* f = fopen(p, "r"); if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        ScriptEv e{}; char cmd[32] = {0}, s[256] = {0};
        int n = sscanf(line, "%d %31s %255s", &e.t, cmd, s);
        if (n < 2) continue;
        e.cmd = cmd; e.s = s;
        sscanf(line, "%*d %*s %d %d", &e.a, &e.b);
        script.push_back(e);
    }
    fclose(f);
}
int scriptGoto = -1; std::string scriptCset;
bool scriptStep(int64_t tms, bool& wantShot, std::string& shotName) {
    while (scriptPos < script.size() && script[scriptPos].t <= tms) {
        ScriptEv& e = script[scriptPos++];
        if (e.cmd == "tap") { touchDown(9000 + (int)scriptPos, (float)e.a, (float)e.b); touchUp(9000 + (int)scriptPos); }
        else if (e.cmd == "down") touchDown(1, (float)e.a, (float)e.b);
        else if (e.cmd == "move") touchMove(1, (float)e.a, (float)e.b);
        else if (e.cmd == "up") touchUp(1);
        else if (e.cmd == "key") { if (e.a >= 0 && e.a < 256) vk[e.a] = e.b != 0; }
        else if (e.cmd == "shot") { wantShot = true; shotName = e.s; }
        else if (e.cmd == "dump") { wantShot = true; shotName = "DUMP"; }
        else if (e.cmd == "quit") quitReq = true;
        else if (e.cmd == "goto") scriptGoto = e.a;   // test: jump to frame (keeps globals)
        else if (e.cmd == "cset") { scriptCset = e.s; for (char& ch : scriptCset) if (ch == '_') ch = ' '; }   // test: "cset name=value,..." (_ = space)
        else if (e.cmd == "pad") {
            bool* f[] = {&pad_.up, &pad_.down, &pad_.left, &pad_.right, &pad_.cross, &pad_.circle, &pad_.square, &pad_.triangle, &pad_.l1, &pad_.r1, &pad_.start, &pad_.select};
            if (e.a >= 0 && e.a < 12) *f[e.a] = e.b != 0;
        }
    }
    return scriptPos >= script.size();
}

void pollInput() {
    mclick = false;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT: quitReq = true; break;
            case SDL_FINGERDOWN:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;   // front panel only
#endif
                { float gx, gy; gfx::touchToGame(ev.tfinger.x, ev.tfinger.y, gx, gy); touchDown((int)ev.tfinger.fingerId, gx, gy); } cursorMode = false; break;
            case SDL_FINGERMOTION:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;
#endif
                { float gx, gy; gfx::touchToGame(ev.tfinger.x, ev.tfinger.y, gx, gy); touchMove((int)ev.tfinger.fingerId, gx, gy); } break;
            case SDL_FINGERUP:
#ifdef __vita__
                if (ev.tfinger.touchId != 1) break;
#endif
                touchUp((int)ev.tfinger.fingerId); break;
#ifndef __vita__
            case SDL_MOUSEBUTTONDOWN: if (ev.button.which != SDL_TOUCH_MOUSEID) { float gx, gy; gfx::screenToGame((float)ev.button.x, (float)ev.button.y, gx, gy); touchDown(-1, gx, gy); } break;
            case SDL_MOUSEMOTION: if (ev.motion.which != SDL_TOUCH_MOUSEID) { float gx, gy; gfx::screenToGame((float)ev.motion.x, (float)ev.motion.y, gx, gy); touchMove(-1, gx, gy); } break;
            case SDL_MOUSEBUTTONUP: if (ev.button.which != SDL_TOUCH_MOUSEID) touchUp(-1); break;
            case SDL_KEYDOWN: case SDL_KEYUP: {
                bool d = ev.type == SDL_KEYDOWN; SDL_Keycode k = ev.key.keysym.sym;
                int v = -1;
                if (k >= 'a' && k <= 'z') v = k - 32; else if (k == SDLK_RETURN) v = 13; else if (k == SDLK_ESCAPE) v = 27;
                else if (k == SDLK_UP) v = 38; else if (k == SDLK_DOWN) v = 40; else if (k == SDLK_LEFT) v = 37; else if (k == SDLK_RIGHT) v = 39; else if (k == SDLK_DELETE) v = 46;
                if (v >= 0) vk[v] = d;
                break;
            }
#endif
            case SDL_CONTROLLERDEVICEADDED: if (!pad) pad = SDL_GameControllerOpen(ev.cdevice.which); break;
            default: break;
        }
    }
    if (pad) {
        auto B = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
        int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX), ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        int rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX), ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        PadState n;
        n.up = B(SDL_CONTROLLER_BUTTON_DPAD_UP) || ly < -12000; n.down = B(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ly > 12000;
        n.left = B(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || lx < -12000; n.right = B(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx > 12000;
        n.cross = B(SDL_CONTROLLER_BUTTON_A); n.circle = B(SDL_CONTROLLER_BUTTON_B);
        n.square = B(SDL_CONTROLLER_BUTTON_X); n.triangle = B(SDL_CONTROLLER_BUTTON_Y);
        n.l1 = B(SDL_CONTROLLER_BUTTON_LEFTSHOULDER); n.r1 = B(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        n.start = B(SDL_CONTROLLER_BUTTON_START); n.select = B(SDL_CONTROLLER_BUTTON_BACK);
        prevPad = pad_; pad_ = n;
        vk['W'] = n.up; vk['S'] = n.down; vk['A'] = n.left; vk['D'] = n.right;
        vk[38] = n.up; vk[40] = n.down; vk[37] = n.left; vk[39] = n.right;
        vk[13] = n.cross;
        vk[27] = n.start;
        // right stick moves a virtual cursor; R1 taps at it (not in the office, where R looks right)
        if (!cursorAllowed) { rx = ry = 0; if (cursorMode) { cursorMode = false; touchUp(-7); } }
        if (abs(rx) > 14000 || abs(ry) > 14000) {
            cursorMode = true;
            curX += rx / 32768.f * 14.f; curY += ry / 32768.f * 14.f;
            curX = std::max(0.f, std::min((float)AW - 1, curX)); curY = std::max(0.f, std::min((float)AH - 1, curY));
            touchMove(-7, curX, curY);
            if (tch.empty() || tch[0].id == -7) { mx = (int)curX; my = (int)curY; }
        }
        bool ct = cursorAllowed && physBtn(n, bindOf(A_CURSOR)), cp = cursorAllowed && physBtn(prevPad, bindOf(A_CURSOR));
        if (ct && !cp) { cursorMode = true; touchDown(-7, curX, curY); }
        if (!ct && cp) touchUp(-7);
    }
}
void tapAt(int id, float x, float y) { touchDown(id, x, y); touchUp(id); }
// hide all input from the game (used while the port's own menu is open)
void blockInput() {
    for (auto& t : tch) endT.push_back(t.id);
    tch.clear(); newT.clear(); mdown = false; mclick = false;
    for (bool& b : vk) b = false;
}
void holdAt(int id, float x, float y, bool on) {
    bool has = false; for (auto& t : tch) if (t.id == id) has = true;
    if (on && !has) touchDown(id, x, y);
    else if (on) touchMove(id, x, y);
    else if (!on && has) touchUp(id);
}
bool cursorVisible() { return cursorMode; }
int cursorX() { return (int)curX; }
int cursorY() { return (int)curY; }
}  // namespace plat
namespace snd { void initSilent(); void advance(int ms); }
namespace plat { extern int scriptGoto; extern std::string scriptCset; void loadScript(const char*); bool scriptStep(int64_t, bool&, std::string&); bool cursorVisible(); int cursorX(); int cursorY(); }

// ------------------------------------------------------------ button shortcuts
static struct { int state = 0, timer = 0, dir = 0, taps = 1; float tx = 0, ty = 0; } macro;
static int panelSel = 0;
static Obj* findObj(Run* rh, const char* name, bool needVisible);
static Obj* panelCursorObj = nullptr;
static int pendTap = 0; static float pendX = 0, pendY = 0;
static void panelCursorAfterStep(Run* rh) {
    if (rh->frameIndex != 3) return;
    static const char* items[5] = {"audio text", "camera text", "ventilation text", "reboot all text", "exit text"};
    Obj* ex = findObj(rh, "exit text", true);
    if (!ex) return;
    // the reboot progress square right of an item: center it on that item's text
    for (Obj* pb : rh->objects) {
        if (pb->dead || pb->def->name != "progress bar") continue;
        for (int k = 0; k < 4; k++) {
            Obj* t = findObj(rh, items[k], true);
            if (!t || abs(t->y - pb->y) > 24) continue;
            int a, b, c, d, e, f, g, h; rh->bbox(t, a, b, c, d); rh->bbox(pb, e, f, g, h);
            pb->y += (b + d) / 2 - (f + h) / 2;
            break;
        }
    }
    Obj* it = findObj(rh, items[panelSel], true);
    Obj* cur = findObj(rh, "cursor", false);
    if (cur && it) {
        cur->x = it->x - 55; cur->y = it->y; cur->shown = true; cur->visible = true; panelCursorObj = cur;
        // center ">>>" vertically on the item's text, just left of it
        int a, b, c, d, e, f, g, h; rh->bbox(it, a, b, c, d); rh->bbox(cur, e, f, g, h);
        cur->y += (b + d) / 2 - (f + h) / 2;
        cur->x += (a - 12) - g;
    }
}
static Obj* findObj(Run* rh, const char* name, bool needVisible) {
    Obj* best = nullptr;   // the one created first
    for (short oi : rh->named(name)) if (OIL* l = rh->getOil(oi)) for (Obj* o : l->objs) if (!o->dead && (!needVisible || (o->visible && o->shown && o->blend < 250))) { if (!best || o->number < best->number) best = o; break; }
    return best;
}
static bool objScreenCenter(Run* rh, Obj* o, float& x, float& y) {
    int x1, y1, x2, y2; rh->bbox(o, x1, y1, x2, y2);
    x = (x1 + x2) / 2.f - rh->winX; y = (y1 + y2) / 2.f - rh->winY;
    return x >= 0 && x < rh->app->w && y >= 0 && y < rh->app->h;
}
static bool tapObj(Run* rh, Obj* o) { float x, y; if (!o || !objScreenCenter(rh, o, x, y)) return false; plat::tapAt(-12, x, y); return true; }

// camera button on the map nearest to the current one in direction (dx,dy); -1 if none
static int nearestCam(Run* rh, const std::vector<Obj*>& cams, int cur, int dx, int dy) {
    if (!dx && !dy) return -1;
    float len = sqrtf((float)(dx * dx + dy * dy)), ux = dx / len, uy = dy / len;
    auto center = [&](Obj* o, float& x, float& y) { int a, b, c, d; rh->bbox(o, a, b, c, d); x = (a + c) / 2.f; y = (b + d) / 2.f; };
    float cx, cy; center(cams[cur], cx, cy);
    int best = -1; float bestS = 1e9f;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (int i = 0; i < (int)cams.size(); i++) {
            if (i == cur) continue;
            float x, y; center(cams[i], x, y);
            float along = (x - cx) * ux + (y - cy) * uy, perp = fabsf((x - cx) * uy - (y - cy) * ux);
            if (along <= 6) continue;
            if (pass == 0 && perp > along * 1.2f) continue;     // first look inside a ~50 degree cone
            float sc = along + perp * 2.5f;
            if (sc < bestS) { bestS = sc; best = i; }
        }
    return best;
}

// ---- secrets on buttons (good ending without touch). Same combos as the console versions (v1.3), with the
// Vita's square in the place of the Switch's Y and L / R in the place of ZL / ZR:
//   office, night 4: hold an arrow (or none = 5) + secret -> keypad 1-9 on the wall (code 395248)
//   office, night 5: hold R + secret -> Shadow Bonnie plush on the desk
//   cam 8: secret -> BB poster;  cam 3: hold R + secret -> Marionette poster
//   night 3: hold L + secret -> the shadow cupcake on the current camera (cams 2, 3, 4, 6)
//   night 2, cam 7: hold secret + diagonal -> arcade buttons (up-left, down-left, up-right, down-right)
bool pcClockEnding(); static void applyPcClock(App* app);
static int counterOf(Run* rh, const char* name) { Obj* o = findObj(rh, name, false); return o ? o->cval.getInt() : 0; }
static void objFrameCenter(Run* rh, Obj* o, float& x, float& y) { int a, b, c, d; rh->bbox(o, a, b, c, d); x = (a + c) / 2.f; y = (b + d) / 2.f; }
// tap an object by its position in the frame; if it is off screen, scroll there first (office only)
static bool secretTap(Run* rh, Obj* o, int taps) {
    using namespace plat;
    if (!o) return false;
    float fx, fy; objFrameCenter(rh, o, fx, fy);
    float sx = fx - rh->winX, sy = fy - rh->winY;
    if (sx >= 8 && sx < rh->app->w - 8) {
        tapAt(-12, sx, sy);
        if (taps > 1) { pendTap = 5; pendX = sx; pendY = sy; }
        return true;
    }
    int maxX = rh->fr->w - rh->app->w;
    macro.state = 1; macro.timer = 0; macro.taps = taps;
    macro.dir = sx < 0 ? -1 : 1;
    macro.tx = fx - (macro.dir > 0 ? maxX : 0); macro.ty = sy;
    return true;
}
static Obj* findByName(Run* rh, const std::string& n, bool vis) { return findObj(rh, n.c_str(), vis); }

// ---- FNaF World: Vita buttons press the game's own touch controls
//   D-pad / left stick = walk (holds the on-screen arrows), square / triangle / circle = attack 1 / 2 / 3,
//   L = switch party, R = hold RUN, cross = tap the middle of the screen (dialogue, "next")
bool gWorld = false;
static void autoBattle(Run* rh); static void statsTrack(Run* rh);
// Freddy in Space on the PC has its own music for the second and third area and for the last boss
static void spaceMusic(Run* rh) {
    static int now = 0;
    if (rh->frameIndex != 35) return;
    if (rh->loopCount <= 2) now = 0;
    int want = counterOf(rh, "final boss") == 1 ? 176 : counterOf(rh, "area") == 3 ? 175 : counterOf(rh, "area") == 2 ? 174 : now;
    if (want != now) { now = want; snd::play(snd::swapSound(-1, want), 0, 0, -1); }
}
// A few things the events cannot do, once per logic step
static void worldFixes(Run* rh) {
    using namespace plat;
    deadZones.clear(); liveZones.clear();
    if (optHideStick) for (Obj* o : rh->objects) if (!o->dead && o->type == 2 && o->visible && o->shown) {
        const bool stick = isStickPart(o) || o->def->name == "map button";
        if (!stick && o->def->name != "party" && o->def->name != "chips" && o->def->name != "chips 2" && o->def->name != "save") continue;
        int a, b, c, d; rh->bbox(o, a, b, c, d); const bool fix = (o->def->oeFlags & 2048) != 0; const float ox = (float)rh->winX, oy = (float)rh->winY; (void)fix;
        (stick ? deadZones : liveZones).push_back({a - ox, b - oy, c - ox, d - oy});
    }
    if (rh->frameIndex == 5) {
        static int held = 0;
        const int stage = counterOf(rh, "victory stage");
        gBattleOn = stage < 2;
        gHoldVictory = false;
        if (stage == 1 && counterOf(rh, "battle") > 0 && !findObj(rh, "target", false)) {
            Obj* m = findObj(rh, "mimic", false); Value* mv = m ? rh->objValue(m, 4) : nullptr;
            if ((findObj(rh, "attack", false) || (mv && mv->getInt() > 0)) && ++held < 480) gHoldVictory = true;   // 8 seconds at most
        } else held = 0;
        // Eye Beam: shots leave in one of 32 directions; bring them onto the enemy they were aimed at
        for (short oi : rh->named("lazer")) if (OIL* l = rh->getOil(oi)) for (Obj* o : l->objs) {
            if (o->dead) continue;
            Obj* best = nullptr; int bd = 1 << 30;
            for (short ti : rh->named("target")) if (OIL* tl = rh->getOil(ti)) for (Obj* t : tl->objs) if (!t->dead) { const int dy = abs(t->y - 70 - o->y), dx = t->x - o->x; if (abs(dx) > 20 && dy < bd) { bd = dy; best = t; } }
            if (best && bd > 2) { const int dx = std::max(1, abs(best->x - o->x)), want = best->y - 70 - o->y; o->y += std::max(-12, std::min(12, want * 24 / std::max(24, dx))); }
        }
    }
    // the Old Man's lake: left and right, pressed again and again at the shore, push Freddy into the water (the PC's secret)
    if (rh->frameIndex == 15) {
        const int l = pad_.left && !prevPad.left, r = pad_.right && !prevPad.right;
        Obj* c = findObj(rh, "center", false); Obj* shore = findObj(rh, "Active 2", false);
        bool tap = l || r;
        if (!tap && mouseClicked()) for (const char* n : {"button left", "button right"}) if (Obj* b = findObj(rh, n, false)) { int x0, y0, x1, y1; rh->bbox(b, x0, y0, x1, y1); if (mouseX() >= x0 && mouseX() < x1 && mouseY() >= y0 && mouseY() < y1) tap = true; }
        if (tap && c && shore && rh->collide(c, shore)) c->y += 1;
    }
    if (rh->frameIndex == 28 && rh->loopCount == 1 && pcClockEnding()) snd::play(150, 1, 0, 100);
}
static void worldControls(Run* rh) {
    using namespace plat;
    statsTrack(rh);
    if (optAuto) autoBattle(rh);
    auto pressed = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    // walking on the map: virtual arrows (both at once = diagonal). SELECT opens / closes the map.
    static bool mapOpen = false;
    if (rh->loopCount <= 2 || rh->frameIndex != 5) mapOpen = false;
    if (pressed(&PadState::select) && rh->frameIndex == 5) mapOpen = !mapOpen;
    int arrows = (pad_.up ? 1 : 0) | (pad_.down ? 2 : 0) | (pad_.left ? 4 : 0) | (pad_.right ? 8 : 0);
    gPadArrows = arrows | (mapOpen ? 16 : 0);   // the map stays open while you walk
    float hx = 0, hy = 0; Obj* ho = pad_.r1 ? findObj(rh, "RUN", false) : nullptr;
    bool on = ho && objScreenCenter(rh, ho, hx, hy);
    holdAt(-13, hx, hy, on);
    int pick = pressed(&PadState::square) ? 0 : pressed(&PadState::triangle) ? 1 : pressed(&PadState::circle) ? 2 : -1;
    if (pick >= 0) {
        std::vector<Obj*> v; for (Obj* o : rh->objects) if (!o->dead && o->def->name == "button" && o->visible && o->shown) v.push_back(o);
        std::stable_sort(v.begin(), v.end(), [](Obj* a, Obj* b) { return a->y < b->y; });
        if (pick < (int)v.size()) tapObj(rh, v[pick]);
    }
    if (pressed(&PadState::l1)) tapObj(rh, findObj(rh, "switch parties", true));
    // DeeDee's fishing: 18 = the menu (cross plays, circle leaves), 19 = fishing (left / right move, cross drops)
    if (rh->frameIndex == 18) {
        if (pressed(&PadState::cross)) tapObj(rh, findObj(rh, "item box", true));
        if (pressed(&PadState::circle)) tapObj(rh, findObj(rh, "Active 2", true));
        return;
    }
    if (rh->frameIndex == 19) {
        gPadArrows = (pad_.left ? 32 : 0) | (pad_.right ? 64 : 0);
        if (pressed(&PadState::cross)) tapObj(rh, findObj(rh, "Active 4", true));
        return;
    }
    // platform minigames (In Space, Rainbow Adventure): cross is the jump button; a short press is a short jump
    if (rh->frameIndex == 35 || rh->frameIndex == 41) {
        Obj* jb = findObj(rh, "dir keypad 2", false); float jx = 0, jy = 0;
        bool held = pad_.cross && jb && objScreenCenter(rh, jb, jx, jy);
        holdAt(-17, jx, jy, held);
        if (rh->frameIndex == 35) {   // Square fires (hold it for steady fire), Down crouches
            if (rh->loopCount <= 2) spaceManual = false;
            fireHeld = pad_.square;
            crouch = pad_.down && !pad_.left && !pad_.right;
            if (crouch) gPadArrows = 0;
            if (pressed(&PadState::square)) { spaceManual = true; rh->fireGun(); }
        }
        // let go of the button: the jump ends there and the fall begins, as on the PC
        if (!pad_.cross && prevPad.cross && counterOf(rh, "spring 2") == 0 && counterOf(rh, "jumped") == 1) {
            if (Obj* up = findObj(rh, "going up", false)) up->cval = Value(0);
            if (Obj* j = findObj(rh, "jumped", false)) j->cval = Value(0);
        }
        if (rh->frameIndex == 41 && plat::optPcPlat && pressed(&PadState::triangle)) tapObj(rh, findObj(rh, "Active 12", true));   // mute voices
        return;
    }
    holdAt(-17, 0, 0, false);
    if (pressed(&PadState::cross)) { if (!tapObj(rh, findObj(rh, "next", true))) tapAt(-12, rh->app->w / 2.f, rh->app->h / 2.f); }
}

static void controlButtons(Run* rh) {
    using namespace plat;
    auto pressed = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    auto act = [&](int a) { return actPressed(a); };
    if (rh->loopCount <= 2) { panelCursorObj = nullptr; pendTap = 0; macro.state = 0; }
    if (pendTap > 0 && --pendTap == 0) tapAt(-16, pendX, pendY);
    // ---- minigames: virtual joystick on D-pad / left stick, X/O = fire buttons
    Obj* dpad = findObj(rh, "vjoy_dpad.Active", false);
    if (dpad && rh->frameIndex != 3 && rh->frameIndex != 1 && rh->frameIndex != 25 && rh->frameIndex != 26) {
        int dx = (pad_.right ? 1 : 0) - (pad_.left ? 1 : 0), dy = (pad_.down ? 1 : 0) - (pad_.up ? 1 : 0);
        float cx, cy; objScreenCenter(rh, dpad, cx, cy);
        holdAt(-13, cx + dx * 70.f, cy + dy * 70.f, dx || dy);
        Obj* f1 = findObj(rh, "vjoy_fire1.Active", false); Obj* f2 = findObj(rh, "vjoy_fire2.Active", false);
        float fx, fy;
        if (f1 && objScreenCenter(rh, f1, fx, fy)) holdAt(-14, fx, fy, actHeld(A_FIRE1)); else holdAt(-14, 0, 0, false);
        if (f2 && objScreenCenter(rh, f2, fx, fy)) holdAt(-15, fx, fy, actHeld(A_FIRE2)); else holdAt(-15, 0, 0, false);
        return;
    }
    holdAt(-13, 0, 0, false); holdAt(-14, 0, 0, false); holdAt(-15, 0, 0, false);
    bool office = rh->frameIndex == 3;
    if (!office) { holdAt(-11, 0, 0, false); holdAt(-10, 0, 0, false); macro.state = 0; return; }
    // macro: scroll fully to one side, then tap a spot
    if (macro.state) holdAt(-11, 0, 0, false);
    if (macro.state == 1) {
        bool done = macro.dir > 0 ? rh->winX >= rh->fr->w - rh->app->w : rh->winX <= 0;
        holdAt(-10, macro.dir > 0 ? 1010.f : 14.f, 384.f, !done);
        if (done || ++macro.timer > 150) { holdAt(-10, 0, 0, false); macro.state = 2; macro.timer = 0; }
        return;
    }
    if (macro.state == 2) {
        if (++macro.timer >= 3) {
            tapAt(-12, macro.tx, macro.ty);
            if (macro.taps > 1) { pendTap = 5; pendX = macro.tx; pendY = macro.ty; }   // double tap (secret spots)
            macro.state = 0; macro.taps = 1;
        }
        return;
    }
    int maxX = rh->fr->w - rh->app->w;
    // state detection
    static const char* panelItems[5] = {"audio text", "camera text", "ventilation text", "reboot all text", "exit text"};
    bool panelOpen = findObj(rh, "exit text", true) != nullptr;
    std::vector<Obj*> cams;
    for (Obj* o : rh->objects) if (!o->dead && o->visible && o->shown && o->def->name.size() == 6 && o->def->name.compare(0, 4, "cam ") == 0) cams.push_back(o);
    bool monitorUp = !cams.empty() && rh->winX >= maxX - 8;
    static bool panelCur = false;
    if (!panelOpen && panelCur) { cursorMode = false; panelCur = false; if (panelCursorObj) { panelCursorObj->x = -999; panelCursorObj->y = -999; panelCursorObj = nullptr; } }
    if (panelOpen) {
        holdAt(-11, 0, 0, false);
        cursorMode = false; panelCur = true;
        if (pressed(&PadState::down)) panelSel = (panelSel + 1) % 5;
        if (pressed(&PadState::up)) panelSel = (panelSel + 4) % 5;
        Obj* it = findObj(rh, panelItems[panelSel], true);

        if (act(A_CONFIRM) && it) {
            if (panelSel == 4) tapAt(-12, 426, 733); else tapObj(rh, it);   // (the game ignores closing during a reboot)
        }
        else if (act(A_PCLOSE)) tapAt(-12, 426, 733);
        return;
    }
    if (monitorUp) {
        holdAt(-11, 0, 0, false);
        // arrows / left stick move to the nearest camera on the map in that direction
        std::sort(cams.begin(), cams.end(), [](Obj* a, Obj* b) { return a->def->name < b->def->name; });
        int cur = 0;
        for (size_t i = 0; i < cams.size(); i++) if (!cams[i]->values.empty() && cams[i]->values[0].getInt() == 1) cur = (int)i;
        // secrets (see secretTap above)
        int sb = bindOf(A_SECRET);
        bool secHeld = sb >= 0 && physBtn(pad_, sb), secPress = secHeld && !physBtn(prevPad, sb), secUsed = false;
        if (secHeld) {
            bool d = (pad_.up || pad_.down) && (pad_.left || pad_.right);
            bool pd = physBtn(prevPad, sb) && (prevPad.up || prevPad.down) && (prevPad.left || prevPad.right);
            if (d && !pd) {
                static const char* ab[4] = {"arcade button", "arcade button 2", "arcade button 3", "arcade button 4"};
                secUsed = secretTap(rh, findObj(rh, ab[pad_.up ? (pad_.left ? 0 : 1) : (pad_.left ? 2 : 3)], false), 1);
            }
        }
        if (secPress && !(pad_.up || pad_.down || pad_.left || pad_.right)) {
            int camNum = atoi(cams[cur]->def->name.c_str() + 4);
            if (pad_.l1) {
                for (int k = 1; k <= 4 && !secUsed; k++) secUsed = tapObj(rh, findByName(rh, "cupcake " + std::to_string(k), true));
            }
            else if (pad_.r1) secUsed = camNum == 3 && secretTap(rh, findObj(rh, "puppet double", false), 2);
            else if (camNum == 8) secUsed = secretTap(rh, findObj(rh, "bb double", false), 2);
        }
        if (!secHeld && (pressed(&PadState::right) || pressed(&PadState::left) || pressed(&PadState::up) || pressed(&PadState::down))) {
            int dx = (pad_.right ? 1 : 0) - (pad_.left ? 1 : 0), dy = (pad_.down ? 1 : 0) - (pad_.up ? 1 : 0);
            int nxt = -1;
            // camera map: fixed routes that follow the corridors (0 = stay); vents use the nearest button
            static const int route[11][4] = {   // up, down, left, right
                {0, 0, 0, 0},
                {6, 0, 0, 2},    // 01
                {5, 0, 1, 3},    // 02
                {4, 0, 2, 0},    // 03
                {10, 3, 5, 0},   // 04
                {8, 2, 6, 4},    // 05
                {7, 1, 0, 5},    // 06
                {0, 6, 0, 8},    // 07
                {9, 5, 7, 9},    // 08
                {0, 5, 8, 10},   // 09
                {0, 4, 9, 0},    // 10
            };
            int num = atoi(cams[cur]->def->name.c_str() + 4);
            if (!optCamMap) {   // Extra Options > Camera Arrows: CYCLE = step through the numbers
                int n = (int)cams.size(), step = (dx > 0 || dy > 0) ? 1 : -1;
                bool vent = num >= 11;
                for (int k = 1; k < n && nxt < 0; k++) {
                    int i = ((cur + step * k) % n + n) % n;
                    if ((atoi(cams[i]->def->name.c_str() + 4) >= 11) == vent) nxt = i;
                }
            } else if (num >= 1 && num <= 10) {
                int d = dy < 0 ? 0 : dy > 0 ? 1 : dx < 0 ? 2 : 3;
                int to = route[num][d];
                if (to) for (size_t i = 0; i < cams.size(); i++) if (atoi(cams[i]->def->name.c_str() + 4) == to) nxt = (int)i;
            } else nxt = nearestCam(rh, cams, cur, dx, dy);
            if (nxt >= 0) tapObj(rh, cams[nxt]);
        }
        if (act(A_CAMCLOSE)) tapAt(-12, 950, 230);                               // monitor down
        if (act(A_MAP)) tapObj(rh, findObj(rh, "toggle button", true));          // cams <-> vents
        if (act(A_MUTE) && !secUsed) tapAt(-12, 114, 44);                        // mute call
        bool ventMode = cams[cur]->def->name >= std::string("cam 11");
        if (act(A_PLAY)) {
            if (ventMode) { float x, y; if (objScreenCenter(rh, cams[cur], x, y)) { tapAt(-12, x, y); pendTap = 6; pendX = x; pendY = y; } }  // double-tap seals the vent
            else tapObj(rh, findObj(rh, "play button", true));  // play audio (lure)
        }
        return;
    }
    // secrets in the office (see secretTap above)
    {
        int sb = bindOf(A_SECRET);
        if (sb >= 0 && physBtn(pad_, sb) && !physBtn(prevPad, sb)) {
            int night = counterOf(rh, "night number");
            int dx = (pad_.right ? 1 : 0) - (pad_.left ? 1 : 0), dy = (pad_.down ? 1 : 0) - (pad_.up ? 1 : 0);
            bool used = false;
            if (pad_.r1 && night == 5) used = secretTap(rh, findObj(rh, "dark", false), 2);
            else if (night == 4) {
                // the plain button is also "mute call": do both (a stray 5 only restarts the code, which begins with 3)
                if (!dx && !dy && bindOf(A_MUTE) == sb && findObj(rh, "mute", true)) tapAt(-17, 114, 44);
                used = secretTap(rh, findByName(rh, "key " + std::to_string((dy + 1) * 3 + dx + 2), false), 1);
            }
            if (used) return;
        }
    }
    // look left / right
    bool l = pad_.left || actHeld(A_LOOKL), r = pad_.right || actHeld(A_LOOKR);
    holdAt(-11, l ? 14.f : 1010.f, 384.f, l != r);
    if (act(A_CAMS)) {                         // camera monitor
        if (rh->winX >= maxX - 8) tapAt(-12, 950, 230);
        else { macro.state = 1; macro.dir = 1; macro.timer = 0; macro.tx = 950; macro.ty = 230; }
    }
    else if (act(A_PANEL)) {                   // system restart (maintenance) panel
        panelSel = 0;
        if (rh->winX <= 8) tapAt(-12, 426, 733);
        else { macro.state = 1; macro.dir = -1; macro.timer = 0; macro.tx = 426; macro.ty = 733; }
    }
    if (act(A_MUTE)) tapAt(-12, 114, 44);      // mute call
}


// ------------------------------------------------------------ Options > Button Mapping (the port's own menu)
static struct { bool open = false, waiting = false, waitRelease = false; int sel = 0; } bm;
static const int BM_ROWS = plat::A_COUNT + 1;   // row 0 = preset
static const int BM_Y0 = 100, BM_RH = 38;
static const int OPT_FRAME = 26;
#define PORT_VERSION "1.0.4"
static bool optItemHit(float x, float y) { return x >= 544 && x < 944 && y >= 520 && y < 650; }
static bool anyPadHeld(const plat::PadState& p) {
    return p.up || p.down || p.left || p.right || p.cross || p.circle || p.square || p.triangle || p.l1 || p.r1 || p.start || p.select;
}
// ---- Options > Extra Options: the port's own settings, drawn in the Options screen's style
static struct { bool open = false; int sel = 0; } ex;
static const int EX_N = 7, EX_EXIT = 7, EX_COL0 = 4;   // items 0-3 in the left column, 4-6 in the right one
static const char* const EX_LABEL[EX_N] = {"Button Mapping", "Camera Arrows", "Stick Cursor", "CRT Filter", "Menu Sounds", "Port Credit", "Loading Icon"};
static std::string exValue(int i) {
    using namespace plat;
    switch (i) {
        case 0: return bindPreset ? "CUSTOM" : "CLASSIC";
        case 1: return optCamMap ? "MAP" : "CYCLE";
        case 2: return optStick ? "ON" : "OFF";
        case 3: return optCRT ? "ON" : "OFF";
        case 4: return optMenuSnd ? "ON" : "OFF";
        case 5: return optCredit ? "ON" : "OFF";
        case 6: return optLoadIcon ? "ON" : "OFF";
    }
    return "EXIT";
}
// same grid as the game's Options: two columns (centres 280 / 744), label tops 56 + 160*row, value 80 px lower
static void exPos(int i, int& cx, int& cy) {
    if (i == EX_EXIT) { cx = 886; cy = 696; return; }
    bool right = i >= EX_COL0;
    cx = right ? 744 : 280; cy = 136 + (right ? i - EX_COL0 : i) * 160;
}
static void menuBlip();
static bool exHit(float x, float y, int& i) {
    for (i = 0; i <= EX_N; i++) {
        int cx, cy; exPos(i, cx, cy);
        if (i == EX_EXIT ? (x >= 624 && x < 944 && y >= 664 && y < 728) : (x >= cx - 200 && x < cx + 200 && y >= cy - 80 && y < cy + 32)) return true;
    }
    return false;
}
static void exActivate(int i) {
    using namespace plat;
    menuBlip();
    switch (i) {
        case 0: bm.open = true; bm.sel = 0; bm.waiting = false; return;
        case 1: optCamMap ^= 1; break;
        case 2: optStick ^= 1; break;
        case 3: optCRT ^= 1; break;
        case 4: optMenuSnd ^= 1; break;
        case 5: optCredit ^= 1; break;
        case 6: optLoadIcon ^= 1; break;
        default: ex.open = false; bm.waitRelease = true; break;
    }
    saveBindings();
}
// returns true while the port's menus own the input (the game then gets none)
static bool bindMenu(Run* rh) {
    using namespace plat;
    if (rh->frameIndex != OPT_FRAME) { bm.open = bm.waiting = bm.waitRelease = ex.open = false; return false; }
    auto pr = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    auto tapPos = [&](float& x, float& y) {
        for (int id : newTouches()) for (auto& t : touches()) if (t.id == id) { x = t.x; y = t.y; return true; }
        return false;
    };
    if (bm.waitRelease) {   // don't let the button that closed the menu reach the game
        if (anyPadHeld(pad_)) return true;
        bm.waitRelease = false; return false;
    }
    float tx, ty; bool tap = tapPos(tx, ty);
    if (!ex.open) {
        if (pr(&PadState::triangle) || (tap && optItemHit(tx, ty))) { ex.open = true; ex.sel = 0; menuBlip(); }
        return ex.open;
    }
    if (!bm.open) {   // Extra Options page
        int old = ex.sel;
        // two columns: 0-3 left, 4-6 right; EXIT under the right column
        auto colOf = [](int i) { return i >= EX_COL0 ? 1 : 0; };
        auto rowOf = [](int i) { return i >= EX_COL0 ? i - EX_COL0 : i; };
        auto at = [](int col, int row) { int n = col ? EX_N - EX_COL0 : EX_COL0; return (row < 0 || row >= n) ? EX_EXIT : col * EX_COL0 + row; };
        if (pr(&PadState::up) || pr(&PadState::down)) {
            int dy = pad_.down ? 1 : -1;
            if (ex.sel == EX_EXIT) ex.sel = dy < 0 ? EX_N - 1 : EX_COL0;
            else ex.sel = at(colOf(ex.sel), rowOf(ex.sel) + dy);
        } else if (pr(&PadState::left) || pr(&PadState::right)) {
            if (ex.sel == EX_EXIT) { if (pad_.left) ex.sel = EX_COL0 - 1; }
            else ex.sel = at(1 - colOf(ex.sel), rowOf(ex.sel));
        }
        if (ex.sel != old) menuBlip();
        int hit;
        if (tap && exHit(tx, ty, hit)) { ex.sel = hit; exActivate(hit); }
        else if (pr(&PadState::cross)) exActivate(ex.sel);
        else if (pr(&PadState::circle) || pr(&PadState::start)) exActivate(EX_EXIT);
        return true;
    }
    // Button Mapping editor (opened from Extra Options; back returns there)
    auto startEdit = [&]() {
        if (!bindPreset) { memcpy(bindCustom, kClassic, sizeof bindCustom); bindPreset = 1; }
        bm.waiting = true;
    };
    if (bm.waiting) {
        int got = -2;
        for (int b = 0; b < 7; b++) if (physBtn(pad_, b) && !physBtn(prevPad, b)) { got = b; break; }
        if (pr(&PadState::start)) got = -1;
        if (got != -2) { bindCustom[bm.sel - 1] = got; bm.waiting = false; saveBindings(); }
        return true;
    }
    if (pr(&PadState::down)) bm.sel = (bm.sel + 1) % BM_ROWS;
    if (pr(&PadState::up)) bm.sel = (bm.sel + BM_ROWS - 1) % BM_ROWS;
    bool activate = pr(&PadState::cross);
    if (tap) {
        int row = (int)((ty - BM_Y0) / BM_RH);
        if (ty >= 680) { bm.open = false; saveBindings(); return true; }   // footer = back
        if (ty >= BM_Y0 && row >= 0 && row < BM_ROWS) { if (row == bm.sel) activate = true; bm.sel = row; }
    }
    if (bm.sel == 0 && (activate || pr(&PadState::left) || pr(&PadState::right))) { bindPreset ^= 1; saveBindings(); }
    else if (bm.sel > 0 && activate) startEdit();
    if (pr(&PadState::triangle)) { memcpy(bindCustom, kClassic, sizeof bindCustom); bindPreset = 0; saveBindings(); }
    if (pr(&PadState::circle) || pr(&PadState::start)) { bm.open = false; saveBindings(); menuBlip(); }
    return true;
}
// ---- menus (title, extras, options): arrows move the game's selection square, X = press, O = back
struct MItem { int x1, y1, x2, y2; Obj* zone; std::string btn; bool bindItem; int bx, by; };   // bx,by: where the square goes
static struct { bool show = false; int sel = 0, frame = -1; std::vector<MItem> items; } mn;
static bool isMenuFrame(Run* rh) { return rh->frameIndex == 1 || rh->frameIndex == 25 || rh->frameIndex == 26; }
static void collectMenu(Run* rh, std::vector<MItem>& v) {
    v.clear();
    auto layerOn = [&](int l) { return l >= (int)rh->layerVisible.size() || rh->layerVisible[l]; };
    int topLayer = -1;
    for (Obj* z : rh->objects) {
        if (z->dead || z->def->name != "olivier_btnTouchzone.Active" || !layerOn(z->layer)) continue;
        int a, b, c, d; rh->bbox(z, a, b, c, d);
        // selectable when a visible button sits under the touch zone
        for (Obj* o : rh->objects) {
            if (o->dead || o->type != 2 || o == z || !o->visible || !o->shown || o->blend >= 250 || !layerOn(o->layer)) continue;
            if (o->def->name.compare(0, 3, "btn") != 0) continue;
            int e, f, g, h; rh->bbox(o, e, f, g, h);
            if (g <= a || c <= e || h <= b || d <= f) continue;
            v.push_back({a, b, c, d, z, o->def->name, false, e - 32, (f + h) / 2 - 8});
            topLayer = std::max(topLayer, z->layer);
            break;
        }
    }
    // a dialog on a higher layer takes over (title: New Game yes/no)
    v.erase(std::remove_if(v.begin(), v.end(), [&](const MItem& m) { return m.zone->layer < topLayer; }), v.end());
    if (rh->frameIndex == OPT_FRAME) v.push_back({544, 520, 944, 650, nullptr, "", true, 744 - 57 - 38, 616 - 8});   // Extra Options ("OPEN" is 115 px wide)
    std::sort(v.begin(), v.end(), [](const MItem& p, const MItem& q) { return p.y1 != q.y1 ? p.y1 < q.y1 : p.x1 < q.x1; });
}
static void menuBlip() { if (plat::optMenuSnd) snd::play(74, 2, 1, -1); }   // the game's menu blip (channel 3)
static void menuNav(Run* rh) {
    using namespace plat;
    if (!isMenuFrame(rh)) { mn.show = false; mn.frame = -1; return; }
    if (mn.frame != rh->frameIndex) { mn.frame = rh->frameIndex; mn.show = false; mn.sel = 0; }
    for (int id : newTouches()) if (id >= 0) mn.show = false;   // a finger on the screen hides the button cursor
    collectMenu(rh, mn.items);
    if (mn.items.empty()) return;   // (buttons can blink out for a frame)
    auto pr = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    if (mn.sel >= (int)mn.items.size()) mn.sel = (int)mn.items.size() - 1;
    bool dir = pr(&PadState::up) || pr(&PadState::down) || pr(&PadState::left) || pr(&PadState::right);
    if (dir) {
        if (!mn.show) { mn.show = true; menuBlip(); return; }
        int dx = (pad_.right ? 1 : 0) - (pad_.left ? 1 : 0), dy = (pad_.down ? 1 : 0) - (pad_.up ? 1 : 0);
        auto& it = mn.items;
        float cx = (it[mn.sel].x1 + it[mn.sel].x2) / 2.f, cy = (it[mn.sel].y1 + it[mn.sel].y2) / 2.f;
        float len = sqrtf((float)(dx * dx + dy * dy)), ux = dx / len, uy = dy / len;
        int best = -1; float bestS = 1e9f;
        for (int pass = 0; pass < 2 && best < 0; pass++)
            for (int i = 0; i < (int)it.size(); i++) {
                if (i == mn.sel) continue;
                float x = (it[i].x1 + it[i].x2) / 2.f, y = (it[i].y1 + it[i].y2) / 2.f;
                float along = (x - cx) * ux + (y - cy) * uy, perp = fabsf((x - cx) * uy - (y - cy) * ux);
                if (along <= 6 || (pass == 0 && perp > along * 1.2f)) continue;
                float sc = along + perp * 2.5f;
                if (sc < bestS) { bestS = sc; best = i; }
            }
        if (best < 0 && dy) best = dy > 0 ? 0 : (int)it.size() - 1;   // wrap around vertically
        if (best >= 0 && best != mn.sel) { mn.sel = best; menuBlip(); }   // the game's menu blip (channel 3)
        if (ENVC("FNAF_MENULOG")) { LOG("menu sel=%d of %d:", mn.sel, (int)it.size()); for (auto& m : it) LOG(" [%s %d,%d-%d,%d]", m.btn.c_str(), m.x1, m.y1, m.x2, m.y2); LOG("\n"); }
        return;
    }
    auto press = [&](const MItem& m) {
        menuBlip();
        if (m.bindItem) { ex.open = true; ex.sel = 0; return; }
        tapObj(rh, m.zone);
    };
    if (pr(&PadState::cross)) {
        if (!mn.show) { mn.show = true; menuBlip(); return; }
        press(mn.items[mn.sel]);
    }
    if (pr(&PadState::circle)) {   // back: Exit / No
        for (auto& m : mn.items) if (m.btn == "btnExit.Active" || m.btn == "btnNo.Active" || m.btn == "btnBack.Active") { press(m); break; }
    }
}
static void drawMenuCursor(Run* rh) {
    if (!mn.show || bm.open || ex.open || !isMenuFrame(rh) || mn.items.empty() || mn.frame != rh->frameIndex) return;
    const MItem& m = mn.items[std::min(mn.sel, (int)mn.items.size() - 1)];
    // same white square the game shows next to a touched button (16x16, left of the button)
    gfx::rect(m.bx, m.by, 16, 16, 0xFFFFFF, 255);
}

static int uiFont(int size, bool bold) { return -100 - (size * 2 + (bold ? 1 : 0)); }
int uiFontOf(int size, bool bold) { return uiFont(size, bold); }
// blocky glowing caps like the game's prerendered option values (white core, yellow-green rim, olive glow)
static const char* pxGlyph(char c) {
    static const char* const G[26] = {
        "#####" "#...#" "#####" "#...#" "#...#",  "####." "#...#" "#####" "#...#" "#####",
        "#####" "#...." "#...." "#...." "#####",  "####." "#...#" "#...#" "#...#" "####.",
        "#####" "#...." "####." "#...." "#####",  "#####" "#...." "####." "#...." "#....",
        "#####" "#...." "#.###" "#...#" "#####",  "#...#" "#...#" "#####" "#...#" "#...#",
        "#####" "..#.." "..#.." "..#.." "#####",  "....#" "....#" "....#" "#...#" "#####",
        "#...#" "#..#." "###.." "#..#." "#...#",  "#...." "#...." "#...." "#...." "#####",
        "#...#" "##.##" "#.#.#" "#...#" "#...#",  "#...#" "##..#" "#.#.#" "#..##" "#...#",
        "#####" "#...#" "#...#" "#...#" "#####",  "#####" "#...#" "#####" "#...." "#....",
        "#####" "#...#" "#...#" "#..#." "###.#",  "#####" "#...#" "####." "#..#." "#...#",
        "#####" "#...." "#####" "....#" "#####",  "#####" "..#.." "..#.." "..#.." "..#..",
        "#...#" "#...#" "#...#" "#...#" "#####",  "#...#" "#...#" "#...#" ".#.#." "..#..",
        "#...#" "#...#" "#.#.#" "##.##" "#...#",  "#...#" ".#.#." "..#.." ".#.#." "#...#",
        "#...#" ".#.#." "..#.." "..#.." "..#..",  "#####" "...#." "..#.." ".#..." "#####"};
    if (c >= 'A' && c <= 'Z') return G[c - 'A'];
    if (c == '>') return "#...." ".##.." "...##" ".##.." "#....";
    if (c == '<') return "....#" "..##." "##..." "..##." "....#";
    return nullptr;
}
static const int PX_U = 5;   // cell size (game pixels)
static int pxWidth(const std::string& t) { return t.empty() ? 0 : (int)t.size() * 6 * PX_U - PX_U; }
static void pxText(const std::string& t, int cx, int cy) {
    const int u = PX_U, x0 = cx - pxWidth(t) / 2, y0 = cy - 5 * u / 2;
    for (int pass = 0; pass < 3; pass++)
        for (size_t i = 0; i < t.size(); i++) {
            const char* g = pxGlyph(t[i]); if (!g) continue;
            for (int k = 0; k < 25; k++) {
                if (g[k] != '#') continue;
                int x = x0 + (int)i * 6 * u + (k % 5) * u, y = y0 + (k / 5) * u;
                if (pass == 0) gfx::rect(x - 5, y - 5, u + 10, u + 10, 0x3D4800, 60);
                else if (pass == 1) gfx::rect(x - 1, y - 1, u + 2, u + 2, 0xC8DC3C, 255);
                else gfx::rect(x, y, u, u, 0xFFFFFF, 255);
            }
        }
}
static const int OPT_X_VAL = 744, OPT_Y_VAL = 616;   // the Options item: right column, last row
static void drawBindMenu(Run* rh) {
    using namespace plat;
    const uint32_t YEL = 0xE4EE78, WHITE = 0xFFFFFF, GREY = 0x9A9A9A;
    Obj* lbl = findObj(rh, "Controller Size.String", false);
    int lf = lbl ? lbl->textFont : uiFont(26, false), lfl = lbl ? (lbl->textFlags & 0xF) : (1 | 4);
    if (!ex.open) {   // the item on the Options screen, under "Forced Subtitles"
        gfx::text(lf, "Extra Options", 544, 536, 400, 48, WHITE, lfl, 255);
        pxText("OPEN", OPT_X_VAL, OPT_Y_VAL);
        return;
    }
    if (!bm.open) {   // Extra Options page (the game's own Options items are hidden meanwhile)
        for (int i = 0; i <= EX_N; i++) {
            int cx, cy; exPos(i, cx, cy);
            std::string v = exValue(i);
            if (i < EX_N) gfx::text(lf, EX_LABEL[i], cx - 200, cy - 80, 400, 48, WHITE, lfl, 255);
            pxText(v, cx, cy);
            if (i == ex.sel) gfx::rect(cx - pxWidth(v) / 2 - 38, cy - 8, 16, 16, 0xFFFFFF, 255);
        }
        gfx::text(lf, std::string("Ported by Nox   V ") + PORT_VERSION, 80, 676, 520, 40, GREY, 4, 255);
        return;
    }
    gfx::rect(0, 0, 1024, 768, 0x000000, 248);
    gfx::text(uiFont(44, true), "BUTTON MAPPING", 0, 30, 1024, 60, YEL, 1 | 4, 255);
    for (int r = 0; r < BM_ROWS; r++) {
        int y = BM_Y0 + r * BM_RH;
        bool sel = r == bm.sel;
        if (sel) gfx::rect(90, y + 2, 844, BM_RH - 4, 0x3C4812, 255);
        uint32_t c = sel ? YEL : WHITE;
        std::string name, val;
        if (r == 0) { name = "Preset"; val = bindPreset ? "< CUSTOM >" : "< CLASSIC >"; }
        else {
            name = kActName[r - 1];
            int b = bindOf(r - 1);
            val = b < 0 ? "-" : kBtnName[b];
            if (sel && bm.waiting) val = "press a button (START = none)";
        }
        gfx::text(uiFont(26, r == 0), name, 120, y, 560, BM_RH, c, 4, 255);
        gfx::text(uiFont(r == 0 || (sel && bm.waiting) ? 24 : 30, true), val, 560, y, 360, BM_RH, (r > 0 && !bindPreset) ? (sel ? YEL : GREY) : c, 1 | 4, 255);
    }
    gfx::text(uiFont(24, false), "↑↓ select    ✕ change    △ reset to Classic    ○ back", 0, 690, 1024, 50, GREY, 1 | 4, 255);
}

// ------------------------------------------------------------ drawing
namespace gfx { void beginCapture(int bg); void panorama(float fB); }
// ------------------------------------------------------------ pause menu (START during a night or a minigame)
namespace snd { void pauseDevice(bool p); }
static struct { bool on = false, waitRelease = false; int sel = 0; } pz;
extern bool gWorld;
static bool pausable(Run* rh) { int f = rh->frameIndex; if (gWorld) return f > 2; return f == 3 || f == 16 || (f >= 19 && f <= 24); }
static void pauseClose() { pz.on = false; pz.waitRelease = true; snd::pauseDevice(false); }
// returns true while paused: the game neither steps nor gets input
bool havePcAnims(); void setPcAnims(bool on); static void switchPcAnims(Run* rh);
#ifdef VITA_OPTIONS_LOCKED
#define VO_LABEL "VITA OPTIONS (V2.0)"
#define VO_PAUSE "VITA OPTIONS  LOCKED"   // the pixel font has no digits or brackets
#else
#define VO_LABEL "VITA OPTIONS"
#define VO_PAUSE VO_LABEL
#endif
// items: RESUME, [FNaF World: SHOW FPS, PC OPTIONS, VITA OPTIONS], QUIT
static std::vector<std::string> pzItems() {
    std::vector<std::string> v = {"RESUME"};
    if (gWorld) { v.push_back(plat::optFps ? "SHOW FPS  ON" : "SHOW FPS  OFF"); v.push_back("PC OPTIONS"); v.push_back(VO_PAUSE); }
    v.push_back(gWorld ? "QUIT TO TITLE" : "QUIT TO MENU");
    return v;
}
static int pzY(Run* rh, int k, int n) {   // centre line of item k, in game pixels
    const float sy = rh->app->h / 768.f;
    if (n >= 6) return (int)((305 + k * 62) * sy);
    if (n >= 5) return (int)((320 + k * 72) * sy);
    return n <= 2 ? (int)((380 + k * 100) * sy) : (int)((350 + k * 90) * sy);
}
// ------------------------------------------------------------ FNaF World: Vita Options + Fazpedia
// Port-only features (not in the PC or Android versions). Opened from the NEW GAME / CONTINUE screen
// (buttons under CONTINUE, or □ / △) and from the pause menu. Buttons are drawn by the port in the style of the
// game's purple menu buttons.
static struct VitaUI {
    bool pc = false;   // PC OPTIONS (true) or VITA OPTIONS
    bool open = false, fromPause = false, almanac = false, waitRelease = false;
    int sel = 0, page = 0, cat = 0;
    int screen = 0;    // 0 list, 1 almanac, 2 statistics, 3 trophies, 4 almanac detail
    int cur = 0, lbtn = -1, lbtnSel = -1;
    int btn = -1, card = -1, cardSel = -1;   // port-made pictures
} vo;
struct AlmEntry { std::string name; int img = -1; int effect = 0, special = 0, hp = 0, strength = 0; };
static std::vector<AlmEntry> almCats[3];   // enemies, bosses, challengers
static std::set<std::string> almSeen;
static bool almLoaded = false;

static void outlinedText(int font, const std::string& t, int x, int y, int w, int h, uint32_t col, int flags) {
    for (int dy = -2; dy <= 2; dy += 2) for (int dx = -2; dx <= 2; dx += 2) if (dx || dy) gfx::text(font, t, x + dx, y + dy, w, h, 0x101010, flags, 255);
    gfx::text(font, t, x, y, w, h, col, flags, 255);
}
// glossy purple bar with a dark rim, like the game's NEW GAME / CONTINUE buttons
static int makeButtonImage(int w, int h, bool lit) {
    std::vector<uint8_t> px((size_t)w * h * 4, 0);
    const float r = 9;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float cx = std::min<float>(x + 0.5f, w - x - 0.5f), cy = std::min<float>(y + 0.5f, h - y - 0.5f);
        float a = 1;
        if (cx < r && cy < r) { float d = r - sqrtf((r - cx) * (r - cx) + (r - cy) * (r - cy)); a = std::max(0.f, std::min(1.f, d + 0.5f)); }
        if (a <= 0) continue;
        float t = (float)y / (h - 1);
        float R = 168 - 70 * t, G = 70 - 30 * t, B = 178 - 60 * t;          // purple, darker at the bottom
        if (t < 0.45f) { float g = 0.35f * (1 - t / 0.45f); R += (255 - R) * g; G += (255 - G) * g; B += (255 - B) * g; }   // gloss
        bool rim = cx < 3 || cy < 3;
        if (rim) { R = lit ? 255 : 40; G = lit ? 214 : 14; B = lit ? 64 : 58; }
        if (lit && !rim) { R = std::min(255.f, R + 30); G = std::min(255.f, G + 20); B = std::min(255.f, B + 30); }
        uint8_t* p = &px[((size_t)y * w + x) * 4];
        p[0] = (uint8_t)R; p[1] = (uint8_t)G; p[2] = (uint8_t)B; p[3] = (uint8_t)(a * 255);
    }
    return gfx::makeImage(w, h, px.data());
}
// dark-blue card with a light rim, like the shop's item boxes
static int makeCardImage(int w, int h, bool lit) {
    std::vector<uint8_t> px((size_t)w * h * 4, 0);
    const float r = 8;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float cx = std::min<float>(x + 0.5f, w - x - 0.5f), cy = std::min<float>(y + 0.5f, h - y - 0.5f);
        float a = 1;
        if (cx < r && cy < r) { float d = r - sqrtf((r - cx) * (r - cx) + (r - cy) * (r - cy)); a = std::max(0.f, std::min(1.f, d + 0.5f)); }
        if (a <= 0) continue;
        bool rim = cx < 3 || cy < 3;
        uint8_t* p = &px[((size_t)y * w + x) * 4];
        if (rim) { p[0] = lit ? 255 : 210; p[1] = lit ? 214 : 220; p[2] = lit ? 64 : 235; }
        else { p[0] = 10; p[1] = 22; p[2] = (uint8_t)(70 + 30 * y / h); }
        p[3] = (uint8_t)(a * (rim ? 255 : 235));
    }
    return gfx::makeImage(w, h, px.data());
}
static const int VB_W = 266, VB_H = 54, TB_W = 194, TB_H = 44, TB_DX = 100, CARD_W = 180, CARD_H = 150;
static void vitaImages() {
    if (vo.btn >= 0) return;
    vo.btn = makeButtonImage(TB_W, TB_H, false);
    vo.card = makeCardImage(CARD_W, CARD_H, false); vo.cardSel = makeCardImage(CARD_W, CARD_H, true);
    vo.lbtn = makeButtonImage(VB_W, 38, false); vo.lbtnSel = makeButtonImage(VB_W, 38, true);
}

// Almanac contents come from the game's own battle events: "enemy type == N" / "boss == N" set the enemy's
// name and force the picture's animation; challengers are the party characters met in challenger battles.
static int animFirstFrame(OIDef* d, int an) {
    if (!d || !d->anims || an < 0 || an >= d->anims->nAnim || !d->anims->exists[an]) return -1;
    for (AnimDir* dir : d->anims->anims[an]->dirs) if (dir && !dir->frames.empty()) return dir->frames[0];
    return -1;
}
static void almanacLoad(App* app) {
    if (almLoaded) return; almLoaded = true;
    FrameDef fd; if (!app->loadFrame(5, fd)) return;
    std::map<int, AlmEntry> en, bo; std::vector<AlmEntry> ch; std::set<std::string> names;
    for (auto& g : fd.groups) {
        int etype = -1, boss = -1; bool chal = false;
        for (auto& c : g.c) {
            OIDef* d = app->oi(c.oi); if (!d || c.p.empty()) continue;
            int v;
            if (d->type == 7 && c.p[0].exp.cmp == 0 && c.p[0].exp.constInt(v)) { if (d->name == "enemy type") etype = v; else if (d->name == "boss") boss = v; }
            if (d->name == "character 2") chal = true;
        }
        if (etype < 0 && boss < 0) continue;
        std::string name; int img = -1, effect = 0, special = 0, hp = 0, strength = 0;
        for (auto& a : g.a) {
            OIDef* d = app->oi(a.oi); if (!d || a.p.empty()) continue;
            if (d->name == "enemy name" && name.empty()) for (auto& t : a.p[0].exp.toks) if (!t.s.empty()) { name = t.s; break; }
            if ((d->name == "target" || d->name == "character 2") && a.p[0].code == 10 && img < 0) img = animFirstFrame(d, a.p[0].s1);
            int v;
            if (d->name == "what attack effect" && a.p[0].exp.constInt(v)) effect = v;
            if (d->name == "enemy attack" && a.p.size() > 1 && a.p[1].exp.constInt(v)) special = v;
            if (d->name == "enemy attack" && a.p.size() == 1 && a.p[0].exp.constInt(v)) special = v;
            if (d->name == "boss life") for (auto& t : a.p[0].exp.toks) if (t.code == 0xFFFF) { hp = t.iv; break; }
            if (d->name == "boss strength") for (auto& t : a.p[0].exp.toks) if (t.code == 0xFFFF) { strength = t.iv; break; }
        }
        if (etype > 0 && !hp) hp = 10 + etype * etype * 5;   // the game's formula at normal difficulty
        if (name.empty() || name == "???" || img < 0) continue;
        if (etype > 0 && etype < 50 && name.find_first_of("%_>") != std::string::npos) continue;   // glitched names stay secret
        AlmEntry e; e.name = name; e.img = img; e.effect = effect; e.special = special; e.hp = hp; e.strength = strength;
        if (etype > 0) { if (!en.count(etype)) en[etype] = e; }
        else if (boss > 0) { if (!bo.count(boss) && !names.count(name)) bo[boss] = e; }
        else if (boss == 0 && chal && !names.count(name)) ch.push_back(e);
        names.insert(name);
    }
    for (auto& kv : en) almCats[0].push_back(kv.second);
    for (auto& kv : bo) almCats[1].push_back(kv.second);
    almCats[2] = ch;
    if (FILE* f = fopen(save_path("almanac.txt").c_str(), "rb")) {
        char line[128]; while (fgets(line, sizeof line, f)) { std::string t(line); while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back(); if (!t.empty()) almSeen.insert(t); }
        fclose(f);
    }
    LOG("almanac: %d enemies, %d bosses, %d challengers, %d seen\n", (int)almCats[0].size(), (int)almCats[1].size(), (int)almCats[2].size(), (int)almSeen.size());
}
// every frame in battle: remember the enemy whose name is on screen
static void almanacTrack(Run* rh) {
    static int tick = 0; if (++tick % 30) return;
    for (Obj* o : rh->objects) {
        if (o->dead || o->type != 3 || !o->visible || !o->shown || o->def->name != "enemy name" || o->text.empty()) continue;
        if (!almSeen.insert(o->text).second) continue;
        if (FILE* f = fopen(save_path("almanac.txt").c_str(), "ab")) { fprintf(f, "%s\n", o->text.c_str()); fclose(f); }
    }
}

// Auto battle: while the attack buttons are up, press one of the ready ones about once a second
static void autoBattle(Run* rh) {
    static uint64_t last = 0;
    uint64_t now = SDL_GetTicks64();
    if (now - last < 900) return;
    std::vector<Obj*> v;
    for (Obj* o : rh->objects) if (!o->dead && o->visible && o->shown && o->def->name == "button" && (!o->mv || o->mtSpeed == 0)) v.push_back(o);
    if (v.empty()) return;
    last = now;
    tapObj(rh, v[rand() % v.size()]);
}

// ------------------------------------------------------------ FNaF World: statistics, trophies, almanac details
// Saved next to the game's own save as vitadata.txt (port-only data: the game never reads it).
struct EnemyRec { int seen = 0, beaten = 0; std::vector<int> areas; };
static std::map<std::string, EnemyRec> recs;
static std::map<std::string, long long> stats;   // battles, wins, fled, tokens, seconds
static std::set<std::string> trophiesGot;
bool gInBattle = false;
static std::string toastText; static uint64_t toastUntil = 0;

struct Trophy { const char* id; const char* title; const char* desc; };
static const Trophy TROPHIES[] = {
    {"win1", "FIRST VICTORY", "Win a battle"},
    {"win50", "VETERAN", "Win 50 battles"},
    {"win250", "UNSTOPPABLE", "Win 250 battles"},
    {"see10", "COLLECTOR", "Meet 10 different enemies"},
    {"seeall", "BESTIARY", "Meet every enemy"},
    {"boss1", "BOSS SLAYER", "Beat a boss"},
    {"bossall", "BOSS HUNTER", "Beat every boss"},
    {"chal5", "NEW CHALLENGERS", "Meet 5 challengers"},
    {"tok1k", "POCKET MONEY", "Earn 1,000 Faz Tokens"},
    {"tok10k", "TYCOON", "Earn 10,000 Faz Tokens"},
    {"flee10", "ESCAPE ARTIST", "Run from 10 battles"},
    {"hours5", "DEDICATED", "Play for 5 hours"},
};
static const int NTROPHY = sizeof(TROPHIES) / sizeof(TROPHIES[0]);

static void vitaDataSave() {
    FILE* f = fopen(save_path("vitadata.txt").c_str(), "wb"); if (!f) return;
    for (auto& kv : stats) fprintf(f, "stat %s %lld\n", kv.first.c_str(), kv.second);
    for (auto& t : trophiesGot) fprintf(f, "trophy %s\n", t.c_str());
    for (auto& kv : recs) {
        fprintf(f, "enemy %d %d", kv.second.seen, kv.second.beaten);
        for (int a : kv.second.areas) fprintf(f, " %d", a);
        fprintf(f, " |%s\n", kv.first.c_str());
    }
    fclose(f);
}
static void vitaDataLoad() {
    static bool done = false; if (done) return; done = true;
    if (FILE* f = fopen(save_path("vitadata.txt").c_str(), "rb")) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            std::string t(line); while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
            char k[64]; long long v;
            if (sscanf(t.c_str(), "stat %63s %lld", k, &v) == 2) stats[k] = v;
            else if (sscanf(t.c_str(), "trophy %63s", k) == 1) trophiesGot.insert(k);
            else if (t.rfind("enemy ", 0) == 0) {
                size_t bar = t.find('|'); if (bar == std::string::npos) continue;
                EnemyRec r; std::istringstream is(t.substr(6, bar - 6)); is >> r.seen >> r.beaten; int a; while (is >> a) r.areas.push_back(a);
                recs[t.substr(bar + 1)] = r;
            }
        }
        fclose(f);
    }
    for (auto& n : almSeen) if (!recs.count(n)) recs[n].seen = 1;   // older almanac.txt
}
static void trophyCheck() {
    auto has = [&](const std::string& n) { auto it = recs.find(n); return it != recs.end() && it->second.seen > 0; };
    auto beat = [&](const std::string& n) { auto it = recs.find(n); return it != recs.end() && it->second.beaten > 0; };
    int seenE = 0, allE = (int)almCats[0].size(); for (auto& e : almCats[0]) seenE += has(e.name);
    int beatB = 0, allB = (int)almCats[1].size(); for (auto& e : almCats[1]) beatB += beat(e.name);
    int seenC = 0; for (auto& e : almCats[2]) seenC += has(e.name);
    long long w = stats["wins"], tk = stats["tokens"];
    bool cond[NTROPHY] = {w >= 1, w >= 50, w >= 250, seenE >= 10, allE > 0 && seenE >= allE, beatB >= 1, allB > 0 && beatB >= allB,
                          seenC >= 5, tk >= 1000, tk >= 10000, stats["fled"] >= 10, stats["seconds"] >= 5 * 3600};
    for (int i = 0; i < NTROPHY; i++) if (cond[i] && trophiesGot.insert(TROPHIES[i].id).second) {
#ifndef VITA_OPTIONS_LOCKED
        toastText = std::string("TROPHY: ") + TROPHIES[i].title; toastUntil = SDL_GetTicks64() + 3500;
#endif
        vitaDataSave();
    }
}
static int counterVal(Run* rh, const char* name) {
    Obj* best = nullptr;   // the one created first
    for (short oi : rh->named(name)) if (OIL* l = rh->getOil(oi)) for (Obj* o : l->objs) if (!o->dead && o->type == 7) { if (!best || o->number < best->number) best = o; break; }
    return best ? best->cval.getInt() : 0;
}
// called every logic step in FNaF World
static int gSlot = 1;   // save slot in use
static void statsTrack(Run* rh) {
    vitaDataLoad();
    static int lastArea = -1; static bool wasBattle = false, won = false; static int tokMax = 0;
    static std::vector<std::string> newFoes;
    static std::set<std::string> foes; static uint64_t lastSec = SDL_GetTicks64(); static int saveTick = 0;
    uint64_t now = SDL_GetTicks64();
    if (rh->frameIndex > 2 && now - lastSec >= 1000) { stats["seconds"] += (now - lastSec) / 1000; lastSec += (now - lastSec) / 1000 * 1000; }
    else if (rh->frameIndex <= 2) lastSec = now;
    if (rh->loopCount % 60 == 10) if (int k = counterVal(rh, "file slot")) gSlot = k;
    bool battle = counterVal(rh, "battle") > 0;
    if (!battle) { Obj* a = findObj(rh, "Area name", false); if (a && a->img >= 0) lastArea = a->img; }
    if (battle && !wasBattle) { stats["battles"]++; won = false; tokMax = 0; foes.clear(); }
    if (battle) {
        for (Obj* o : rh->objects) if (!o->dead && o->type == 3 && o->visible && o->shown && o->def->name == "enemy name" && !o->text.empty() && o->text != "???") {
            if (foes.insert(o->text).second) {
                EnemyRec& r = recs[o->text]; r.seen++;
                if (lastArea >= 0 && std::find(r.areas.begin(), r.areas.end(), lastArea) == r.areas.end() && r.areas.size() < 6) r.areas.push_back(lastArea);
                if (almSeen.insert(o->text).second) newFoes.push_back(o->text);   // written after the battle: no file access in the middle of it
            }
        }
        if (!won && findObj(rh, "victory", false)) { won = true; stats["wins"]++; for (auto& n : foes) recs[n].beaten++; }
        if (won) tokMax = std::max(tokMax, counterVal(rh, "tokens"));
    }
    if (!battle && wasBattle) {
        if (won) stats["tokens"] += tokMax; else stats["fled"]++;
        if (!newFoes.empty()) { if (FILE* f = fopen(save_path("almanac.txt").c_str(), "ab")) { for (auto& n : newFoes) fprintf(f, "%s\n", n.c_str()); fclose(f); } newFoes.clear(); }
        vitaDataSave(); trophyCheck();
    }
    wasBattle = battle; gInBattle = battle;
    if (++saveTick % 3600 == 0) { vitaDataSave(); trophyCheck(); }
}
static void drawToast(Run* rh) {
    if (SDL_GetTicks64() > toastUntil || toastText.empty()) return;
    int W = rh->app->w;
    gfx::rect(W / 2 - 220, 8, 440, 40, 0x101040, 220);
    gfx::rect(W / 2 - 220, 8, 440, 3, 0xFFD640, 255);
    outlinedText(uiFont(20, true), toastText, W / 2 - 220, 10, 440, 38, 0xFFD640, 1 | 4);
}
static std::string fmtTime(long long s) { char b[32]; snprintf(b, sizeof b, "%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60); return b; }

struct VoItem { std::string name; int* v = nullptr; const char* on = "ON"; const char* off = "OFF"; };
bool havePcText(); bool havePcScenes();
static std::vector<VoItem> voItems(bool pc) {
    using namespace plat;
    if (!pc) return {{"AUTO BATTLE", &optAuto}, {"FAST BATTLES", &optFast}, {"ENEMY HP BARS", &optHpBar}, {"FRAME SKIP", &optSkip},
            {"LOADING ICON", &optLoadIcon}, {"PORT CREDIT", &optCredit}, {"FAZPEDIA"}, {"STATISTICS"}, {"TROPHIES"}, {"BACK"}};
    std::vector<VoItem> v;   // everything taken from the PC version; what the data does not have is left out
    if (havePcScenes()) { v.push_back({"PC INTRO", &optPcIntro}); v.push_back({"PC ENDING SCENE", &optPcEnd}); }
    if (havePcAnims()) v.push_back({"PC ANIMATIONS", &optPcAnim});
    v.push_back({"PC EFFECTS", &optPcFx});
    if (havePcText()) v.push_back({"PC DIALOGUE", &optPcText});
    if (snd::havePcMusic()) v.push_back({"PC MUSIC", &optPcMus});
    v.push_back({"PC PLATFORMS", &optPcPlat});
    v.push_back({"JOYSTICK", &optHideStick, "OFF (PC)", "ON"});
    v.push_back({"SHOW FPS", &optFps});
    v.push_back({"BACK"});
    return v;
}
static std::string voLabel(const VoItem& it) {
    if (!it.v) return it.name;
    if (it.v == &plat::optPcIntro) return it.name + (*it.v == 0 ? ":  OFF" : *it.v == 1 ? ":  FIRST START" : ":  ALWAYS");
    return it.name + ":  " + (*it.v ? it.on : it.off);
}
static const int VL_H = 38;   // list buttons
static int voY(Run* rh, int k) { return 68 + k * 38; }   // centre of item k (800x480 game pixels)

static void vitaOptionsOpen(Run* rh, bool fromPause, bool pc) {
    vo.pc = pc; toastUntil = 0;
    vitaImages(); if (!pc) almanacLoad(rh->app);
    vo.open = true; vo.fromPause = fromPause; vo.almanac = false; vo.screen = 0; vo.sel = 0; vo.waitRelease = true; vitaDataLoad();
    if (!fromPause) snd::pauseDevice(true);
}
#ifdef VITA_OPTIONS_LOCKED
static void voLockedToast() { toastText = "VITA OPTIONS - COMING IN V2.0"; toastUntil = SDL_GetTicks64() + 2500; }
#endif
static void vitaOptionsClose() {
    vo.open = false; vo.almanac = false;
    if (!vo.fromPause) { snd::pauseDevice(false); pz.waitRelease = true; }
}
// the NEW GAME / CONTINUE screen: our buttons sit in one row below CONTINUE
static bool voTitleButton(Run* rh, float& x, float& y) {
    if (rh->frameIndex != 3) return false;
    Obj* ng = findObj(rh, "new game", true); Obj* co = findObj(rh, "continue", true);
    if (!ng || !co) return false;
    float x1, y1, x2, y2;
    if (!objScreenCenter(rh, ng, x1, y1) || !objScreenCenter(rh, co, x2, y2)) return false;
    x = x2; y = y2 + (y2 - y1);
    return true;
}
// returns true while the Vita Options (or the Almanac) is open: the game is frozen
static void pcLayout(Run* rh);
static bool vitaMenu(Run* rh) {
    using namespace plat;
    if (!gWorld) return false;
    auto pr = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    if (!vo.open) {
        float bx, by;
        if (pz.on || !voTitleButton(rh, bx, by)) return false;
        auto hit = [&](float x) { return mouseClicked() && fabsf(mouseX() - x) < TB_W / 2 && fabsf(mouseY() - by) < TB_H / 2 + 4; };
        if (pr(&PadState::square) || hit(bx - TB_DX)) { vitaOptionsOpen(rh, false, true); return true; }
        if (pr(&PadState::triangle) || hit(bx + TB_DX)) {
#ifdef VITA_OPTIONS_LOCKED
            voLockedToast();   // release v1.x: Vita Options are shown but locked (they arrive in v2.0)
#else
            vitaOptionsOpen(rh, false, false);
#endif
            return true;
        }
        return false;
    }
    if (vo.waitRelease) { if (anyPadHeld(pad_) || mouseDown()) return true; vo.waitRelease = false; }
    const int W = rh->app->w, H = rh->app->h;
    const bool tap = mouseClicked(); const float tx = (float)mouseX(), ty = (float)mouseY();
    if (vo.screen == 4) {   // almanac detail
        if (pr(&PadState::circle) || pr(&PadState::cross) || tap) vo.screen = 1;
        return true;
    }
    if (vo.screen == 2 || vo.screen == 3) {   // statistics / trophies
        int pages = vo.screen == 3 ? (NTROPHY + 5) / 6 : 1;
        if (pr(&PadState::right) || pr(&PadState::r1) || pr(&PadState::down)) vo.page = (vo.page + 1) % pages;
        if (pr(&PadState::left) || pr(&PadState::l1) || pr(&PadState::up)) vo.page = (vo.page + pages - 1) % pages;
        if (pr(&PadState::circle) || (tap && ty > H - 50)) vo.screen = 0;
        else if (tap && vo.screen == 3) vo.page = (vo.page + 1) % pages;
        return true;
    }
    if (vo.screen == 1) {   // almanac grid: d-pad moves the cursor, L/R category, ✕ details
        auto& L = almCats[vo.cat]; int n = (int)L.size(); int pages = std::max(1, (n + 7) / 8);
        if (pr(&PadState::circle)) { vo.screen = 0; return true; }
        if (pr(&PadState::r1)) { vo.cat = (vo.cat + 1) % 3; vo.page = 0; vo.cur = 0; return true; }
        if (pr(&PadState::l1)) { vo.cat = (vo.cat + 2) % 3; vo.page = 0; vo.cur = 0; return true; }
        int idx = vo.page * 8 + vo.cur;
        if (pr(&PadState::right)) idx++;
        if (pr(&PadState::left)) idx--;
        if (pr(&PadState::down)) idx += 4;
        if (pr(&PadState::up)) idx -= 4;
        if (n > 0) { idx = ((idx % n) + n) % n; vo.page = idx / 8; vo.cur = idx % 8; }
        if (pr(&PadState::cross) && n > 0) vo.screen = 4;
        if (tap) {
            if (ty < 52) { int c = (int)(tx / (W / 3.f)); if (c >= 0 && c < 3 && c != vo.cat) { vo.cat = c; vo.page = 0; vo.cur = 0; } }
            else if (ty > H - 50 && tx < 160) { vo.page = (vo.page + pages - 1) % pages; vo.cur = 0; }
            else if (ty > H - 50 && tx > W - 160) { vo.page = (vo.page + 1) % pages; vo.cur = 0; }
            else if (ty > H - 50) vo.screen = 0;
            else for (int i = 0; i < 8; i++) {
                int cx = 20 + (i % 4) * (CARD_W + 15), cy = 56 + (i / 4) * (CARD_H + 12);
                if (tx >= cx && tx < cx + CARD_W && ty >= cy && ty < cy + CARD_H && vo.page * 8 + i < n) { vo.cur = i; vo.screen = 4; }
            }
        }
        return true;
    }
    auto items = voItems(vo.pc); int n = (int)items.size();
    if (pr(&PadState::up)) vo.sel = (vo.sel + n - 1) % n;
    if (pr(&PadState::down)) vo.sel = (vo.sel + 1) % n;
    int pick = -1;
    if (tap) for (int k = 0; k < n; k++) if (fabsf(ty - voY(rh, k)) < 18 && fabsf(tx - W / 2.f) < VB_W / 2 + 40) { vo.sel = k; pick = k; }
    if (pr(&PadState::cross)) pick = vo.sel;
    if (pr(&PadState::circle)) pick = n - 1;
    if (pick >= 0) {
        const std::string& it = items[pick].name;
        if (pick == n - 1) vitaOptionsClose();
        else if (it == "FAZPEDIA") { vo.screen = 1; vo.page = 0; vo.cat = 0; vo.cur = 0; }
        else if (it == "STATISTICS") { vo.screen = 2; vo.page = 0; }
        else if (it == "TROPHIES") { vo.screen = 3; vo.page = 0; trophyCheck(); }
        else if (int* v = items[pick].v) {
            *v = v == &optPcIntro ? (*v + 1) % 3 : !*v; saveBindings();
            if (v == &optPcAnim) switchPcAnims(rh);
            if (v == &optHideStick) pcLayout(rh);
            if (v == &optPcEnd) applyPcClock(rh->app);
            if (v == &optPcMus) snd::switchPcMusic();
        }
    }
    return true;
}
static void drawFit(int img, int x, int y, int w, int h, bool known) {   // a picture scaled to fit a box, centred
    const ImgInfo* ii = gfx::info(img); if (!ii) return;
    float sc = std::min(1.5f, std::min(w / (float)ii->w, h / (float)ii->h));
    float px = x + w / 2.f - ii->w * sc / 2 + ii->hx * sc, py = y + h / 2.f - ii->h * sc / 2 + ii->hy * sc;
    gfx::image(img, px, py, sc, sc, 0, known ? 255 : 230, known ? 0xFFFFFF : 0x000000, false);
}
// Enemy HP bars (port option): the game keeps each enemy's damage in its value 11 and dies below -"enemy max life"
static void drawEnemyHp(Run* rh) {
    if (!plat::optHpBar || !gInBattle || vo.open || counterVal(rh, "boss") > 0) return;
    int mx = counterVal(rh, "enemy max life"); if (mx <= 0) return;
    for (Obj* o : rh->objects) {
        if (o->dead || !o->visible || !o->shown || o->def->name != "target" || o->values.size() <= 11) continue;
        double dmg = -o->values[11].getDouble();
        if (dmg > mx) continue;
        int x1, y1, x2, y2; rh->bbox(o, x1, y1, x2, y2);
        int cx = (x1 + x2) / 2 - rh->winX, top = y1 - rh->winY - 12;
        if (top < 4) top = 4;
        float f = std::max(0.0, std::min(1.0, 1.0 - dmg / mx));
        gfx::rect(cx - 36, top, 72, 9, 0x000000, 220);
        gfx::rect(cx - 35, top + 1, (int)(70 * f), 7, f > 0.5f ? 0x30D040 : f > 0.25f ? 0xE0C020 : 0xE03030, 255);
    }
}
static void drawVitaUI(Run* rh) {
    if (!gWorld) return;
    const int W = rh->app->w, H = rh->app->h;
    drawEnemyHp(rh);
    drawToast(rh);
    if (!vo.open) {   // our button on the NEW GAME / CONTINUE screen
        float bx, by;
        if (!pz.on && voTitleButton(rh, bx, by)) {
            vitaImages();
            // side by side in one row: the trophies stand right below and to the left
            auto button = [&](float x, const char* t, int size, uint32_t tint, uint32_t col) {
                gfx::image(vo.btn, x - TB_W / 2, by - TB_H / 2, 1, 1, 0, 255, tint, false);
                outlinedText(uiFont(size, true), t, (int)x - TB_W / 2, (int)by - TB_H / 2, TB_W, TB_H, col, 1 | 4);
            };
            button(bx - TB_DX, "PC OPTIONS", 20, 0xFFFFFF, 0xFFFFFF);
#ifdef VITA_OPTIONS_LOCKED
            button(bx + TB_DX, VO_LABEL, 14, 0x808080, 0xB0B0B0);
#else
            button(bx + TB_DX, VO_LABEL, 20, 0xFFFFFF, 0xFFFFFF);
#endif
        }
        return;
    }
    gfx::rect(0, 0, W, H, 0x000000, vo.screen ? 230 : 200);
    if (vo.screen == 1 || vo.screen == 4) {
        static const char* const CAT[3] = {"ENEMIES", "BOSSES", "CHALLENGERS"};
        auto& L = almCats[vo.cat]; int pages = std::max(1, ((int)L.size() + 7) / 8);
        if (vo.screen == 4 && vo.page * 8 + vo.cur < (int)L.size()) {
            const AlmEntry& e = L[vo.page * 8 + vo.cur];
            auto it = recs.find(e.name); bool known = almSeen.count(e.name) > 0;
            EnemyRec r = it != recs.end() ? it->second : EnemyRec();
            gfx::image(vo.card, 40, 60, 330.f / CARD_W, 330.f / CARD_H, 0, 255, 0xFFFFFF, false);
            drawFit(e.img, 60, 80, 290, 290, known);
            outlinedText(uiFont(30, true), known ? e.name : "???", 400, 64, W - 420, 44, 0xFFD640, 4);
            outlinedText(uiFont(18, true), CAT[vo.cat], 400, 104, W - 420, 26, 0xB0B0B0, 4);
            char b[96];
            snprintf(b, sizeof b, "Met in battle:  %d", r.seen); outlinedText(uiFont(20, true), b, 400, 150, W - 420, 30, 0xFFFFFF, 4);
            snprintf(b, sizeof b, "Beaten:  %d", r.beaten); outlinedText(uiFont(20, true), b, 400, 182, W - 420, 30, 0xFFFFFF, 4);
            // moves: the hit effect the game plays for its attack, and its special attack if it has one
            static const char* const EFF[12] = {"-", "Strike", "Bite", "Bite", "Hook", "Pow", "Pow", "Claw", "Claw", "Slash", "Bubbles", "Bubbles"};
            // special attacks named only where the game's own objects make it clear (balloons, toxic bite, hose, wall)
            static const char* const SPC[12] = {"", "Balloons", "Special", "Special", "Special", "Special", "Toxic bite",
                                                "Special", "Water hose", "Special", "Wall", "Special"};
            std::string mv = known ? EFF[std::min(11, std::max(0, e.effect))] : "???";
            if (known && e.special > 0 && e.special < 12) mv += std::string(" + ") + SPC[e.special];
            outlinedText(uiFont(20, true), "Moves:", 400, 214, 110, 30, 0xFFFFFF, 4);
            outlinedText(uiFont(18, true), mv, 500, 214, W - 510, 30, 0xFFD640, 4);
            if (e.hp > 0) { snprintf(b, sizeof b, "HP:  %s", known ? std::to_string(e.hp).c_str() : "???"); outlinedText(uiFont(20, true), b, 400, 244, W - 420, 30, 0xFFFFFF, 4); }
            if (e.strength > 0 && known) { snprintf(b, sizeof b, "Strength:  %d+", e.strength); outlinedText(uiFont(20, true), b, 600, 244, W - 610, 30, 0xFFFFFF, 4); }
            outlinedText(uiFont(20, true), "Seen in:", 400, 282, W - 420, 30, 0xFFFFFF, 4);
            if (r.areas.empty()) outlinedText(uiFont(18, false), known ? "-" : "???", 410, 314, W - 430, 26, 0xB0B0B0, 4);
            for (size_t k = 0; k < r.areas.size() && k < 4; k++) {   // the game's own area name pictures
                const ImgInfo* ii = gfx::info(r.areas[k]); if (!ii) continue;
                gfx::image(r.areas[k], 410 + ii->hx, 314 + (int)k * 30 + ii->hy, 1, 1, 0, 255, 0xFFFFFF, false);
            }
            gfx::text(uiFont(14, false), "○ back", 0, H - 22, W, 20, 0x9A9A9A, 1 | 4, 255);
            return;
        }
        for (int c = 0; c < 3; c++) outlinedText(uiFont(c == vo.cat ? 26 : 20, true), CAT[c], c * W / 3, 8, W / 3, 40, c == vo.cat ? 0xFFD640 : 0xB0B0B0, 1 | 4);
        int seen = 0; for (auto& e : L) seen += almSeen.count(e.name) ? 1 : 0;
        for (int i = 0; i < 8; i++) {
            int idx = vo.page * 8 + i; if (idx >= (int)L.size()) break;
            int cx = 20 + (i % 4) * (CARD_W + 15), cy = 56 + (i / 4) * (CARD_H + 12);
            gfx::image(i == vo.cur ? vo.cardSel : vo.card, cx, cy, 1, 1, 0, 255, 0xFFFFFF, false);
            const AlmEntry& e = L[idx]; bool known = almSeen.count(e.name) > 0;
            drawFit(e.img, cx + 10, cy + 8, CARD_W - 20, CARD_H - 44, known);
            outlinedText(uiFont(18, true), known ? e.name : "???", cx, cy + CARD_H - 34, CARD_W, 30, 0xFFFFFF, 1 | 4);
        }
        char foot[96]; snprintf(foot, sizeof foot, "%d / %d seen     page %d / %d", seen, (int)L.size(), vo.page + 1, pages);
        outlinedText(uiFont(18, false), "◀", 10, H - 44, 150, 40, 0xFFFFFF, 4);
        outlinedText(uiFont(18, false), foot, 0, H - 44, W, 40, 0xFFFFFF, 1 | 4);
        outlinedText(uiFont(18, false), "▶", W - 160, H - 44, 150, 40, 0xFFFFFF, 2 | 4);
        gfx::text(uiFont(14, false), "✛ choose   ✕ details   L/R category   ○ back", 0, H - 18, W, 18, 0x9A9A9A, 1 | 4, 255);
        return;
    }
    if (vo.screen == 2) {
        outlinedText(uiFont(30, true), "STATISTICS", 0, 14, W, 44, 0xFFFFFF, 1 | 4);
        int beaten = 0, met = 0; for (auto& kv : recs) { met += kv.second.seen > 0; beaten += kv.second.beaten > 0; }
        char b[8][96];
        snprintf(b[0], 96, "Play time|%s", fmtTime(stats["seconds"]).c_str());
        snprintf(b[1], 96, "Battles|%lld", stats["battles"]);
        snprintf(b[2], 96, "Victories|%lld", stats["wins"]);
        snprintf(b[3], 96, "Ran away / lost|%lld", stats["fled"]);
        snprintf(b[4], 96, "Faz Tokens earned|%lld", stats["tokens"]);
        snprintf(b[5], 96, "Different foes met|%d", met);
        snprintf(b[6], 96, "Different foes beaten|%d", beaten);
        snprintf(b[7], 96, "Trophies|%d / %d", (int)trophiesGot.size(), NTROPHY);
        for (int i = 0; i < 8; i++) {
            std::string t(b[i]); size_t bar = t.find('|');
            gfx::image(vo.card, 120, 70 + i * 46, (W - 240.f) / CARD_W, 40.f / CARD_H, 0, 255, 0xFFFFFF, false);
            outlinedText(uiFont(20, true), t.substr(0, bar), 140, 70 + i * 46, W - 280, 40, 0xFFFFFF, 4);
            outlinedText(uiFont(20, true), t.substr(bar + 1), 140, 70 + i * 46, W - 280, 40, 0xFFD640, 2 | 4);
        }
        gfx::text(uiFont(14, false), "○ back", 0, H - 22, W, 20, 0x9A9A9A, 1 | 4, 255);
        return;
    }
    if (vo.screen == 3) {
        int pages = (NTROPHY + 5) / 6;
        char t[64]; snprintf(t, sizeof t, "TROPHIES  %d / %d", (int)trophiesGot.size(), NTROPHY);
        outlinedText(uiFont(30, true), t, 0, 14, W, 44, 0xFFFFFF, 1 | 4);
        for (int i = 0; i < 6; i++) {
            int idx = vo.page * 6 + i; if (idx >= NTROPHY) break;
            bool got = trophiesGot.count(TROPHIES[idx].id) > 0;
            int y = 66 + i * 58;
            gfx::image(got ? vo.cardSel : vo.card, 90, y, (W - 180.f) / CARD_W, 52.f / CARD_H, 0, 255, 0xFFFFFF, false);
            outlinedText(uiFont(20, true), got ? "★" : "☆", 104, y, 40, 52, got ? 0xFFD640 : 0x707070, 1 | 4);
            outlinedText(uiFont(20, true), TROPHIES[idx].title, 150, y + 2, W - 320, 26, got ? 0xFFD640 : 0xC0C0C0, 4);
            outlinedText(uiFont(16, false), TROPHIES[idx].desc, 150, y + 26, W - 320, 24, 0xFFFFFF, 4);
        }
        char f[48]; snprintf(f, sizeof f, "page %d / %d", vo.page + 1, pages);
        outlinedText(uiFont(16, false), f, 0, H - 46, W, 24, 0xFFFFFF, 1 | 4);
        gfx::text(uiFont(14, false), "◀▶ page   ○ back", 0, H - 22, W, 20, 0x9A9A9A, 1 | 4, 255);
        return;
    }
    outlinedText(uiFont(28, true), vo.pc ? "PC OPTIONS" : "VITA OPTIONS", 0, 10, W, 40, 0xFFFFFF, 1 | 4);
    auto items = voItems(vo.pc);
    for (int k = 0; k < (int)items.size(); k++) {
        int y = voY(rh, k);
        gfx::image(k == vo.sel ? vo.lbtnSel : vo.lbtn, W / 2 - VB_W / 2, y - 17, 1, 34.f / 38.f, 0, 255, 0xFFFFFF, false);
        std::string label = voLabel(items[k]);
        outlinedText(uiFont(18, true), label, W / 2 - VB_W / 2, y - 17, VB_W, 34, 0xFFFFFF, 1 | 4);
    }
    gfx::text(uiFont(14, false), "✕ change   ○ back", 0, H - 18, W, 18, 0x9A9A9A, 1 | 4, 255);
}

// Map screen without the on-screen joystick: PARTY / CHIPS / BYTES / SAVE go to the bottom-left corner, as on the PC
static void pcLayout(Run* rh) {
    if (!gWorld || rh->frameIndex != 5) return;
    if (Obj* in = findObj(rh, "in", false)) { in->x = 2087; in->y = 707; }   // the house's door: outside the map on Android
    static const struct { const char* n; int ax, ay, px, py; } M[] = {{"party", 313, 24, 68, 455}, {"chips", 428, 24, 183, 455}, {"chips 2", 542, 24, 297, 455}, {"save", 657, 24, 412, 455}};
    for (auto& m : M) for (Obj* o : rh->objects) if (o->type == 2 && !o->dead && o->def->name == m.n) { o->x = plat::optHideStick ? m.px : m.ax; o->y = plat::optHideStick ? m.py : m.ay; }
}
static bool pauseMenu(Run* rh) {
    using namespace plat;
    if (vo.open) return vitaMenu(rh);
    auto pr = [&](bool PadState::*b) { return pad_.*b && !(prevPad.*b); };
    if (pz.waitRelease) { if (anyPadHeld(pad_)) return true; pz.waitRelease = false; return false; }
    if (!pausable(rh) || bm.open || ex.open) { if (pz.on) pauseClose(); return false; }
    if (!pz.on) {
        if (!pr(&PadState::start)) return false;
        pz.on = true; pz.sel = 0; snd::pauseDevice(true);
        return true;
    }
    const std::vector<std::string> items = pzItems(); const int n = (int)items.size();
    if (pr(&PadState::up)) pz.sel = (pz.sel + n - 1) % n;
    if (pr(&PadState::down)) pz.sel = (pz.sel + 1) % n;
    int pick = -1;
    const float sy = rh->app->h / 768.f, sx = rh->app->w / 1024.f, half = (n <= 2 ? 40 : n >= 6 ? 31 : 36) * sy;
    for (int id : newTouches()) for (auto& t : touches()) if (t.id == id)
        for (int k = 0; k < n; k++) if (t.y >= pzY(rh, k, n) - half && t.y < pzY(rh, k, n) + half && t.x >= 200 * sx && t.x < 824 * sx) { pz.sel = k; pick = k; }
    if (pr(&PadState::cross)) pick = pz.sel;
    if (pr(&PadState::circle) || pr(&PadState::start)) pick = 0;
    if (pick == 0) pauseClose();
    else if (pick > 0 && items[pick].rfind("SHOW FPS", 0) == 0) { optFps ^= 1; saveBindings(); }
    else if (pick == n - 1) { pauseClose(); rh->nextFrame = gWorld ? 2 : 1; }   // back to the title screen (progress is kept, like quitting the app)
    else if (pick > 0 && items[pick] == "PC OPTIONS") vitaOptionsOpen(rh, true, true);
#ifdef VITA_OPTIONS_LOCKED
    else if (pick > 0 && items[pick] == VO_PAUSE) voLockedToast();
#else
    else if (pick > 0 && items[pick] == VO_PAUSE) vitaOptionsOpen(rh, true, false);   // over the pause menu
#endif
    return true;
}
static void drawPause(Run* rh) {
    if (!pz.on) return;
    gfx::rect(0, 0, rh->app->w, rh->app->h, 0x000000, 190);
    int cx = rh->app->w / 2;
    const float sy = rh->app->h / 768.f;
    const std::vector<std::string> items = pzItems(); const int n = (int)items.size();
    pxText("PAUSED", cx, (int)((n <= 2 ? 250 : 220) * sy));
    for (int k = 0; k < n; k++) {
        int y = pzY(rh, k, n);
        pxText(items[k], cx, y);
        if (items[k] == "VITA OPTIONS  LOCKED") gfx::rect(cx - pxWidth(items[k]) / 2 - 4, y - 18, pxWidth(items[k]) + 8, 36, 0x000000, 150);   // locked
        if (k == pz.sel) gfx::rect(cx - pxWidth(items[k]) / 2 - 38, y - 8, 16, 16, 0xFFFFFF, 255);
    }
    gfx::text(uiFont(24, false), "✕ select    ○ / START resume", 0, (int)(640 * sy), rh->app->w, 50, 0x9A9A9A, 1 | 4, 255);
}
// Extra Options > CRT Filter: soft scanlines over the 8-bit minigames
static void drawCRT(Run* rh) {
    int f = rh->frameIndex;
    if (!plat::optCRT || !(f == 16 || (f >= 19 && f <= 24))) return;
    for (int y = 0; y < rh->app->h; y += 4) gfx::rect(0, y + 2, rh->app->w, 2, 0x000000, 70);
    for (int i = 0; i < 6; i++) {   // darker edges
        int a = 60 - i * 10, w = 6 + i * 6;
        gfx::rect(0, 0, w, rh->app->h, 0x000000, a / 3); gfx::rect(rh->app->w - w, 0, w, rh->app->h, 0x000000, a / 3);
    }
}

// Pause menu > SHOW FPS: pictures really shown per second, top-left corner
static void drawFps() {
    static uint64_t since = 0; static int shown = 0, fps = 0;
    uint64_t now = SDL_GetPerformanceCounter(), hz = SDL_GetPerformanceFrequency();
    if (!since) since = now;
    shown++;
    if (now - since >= hz / 2) { fps = (int)(shown * (double)hz / (now - since) + 0.5); shown = 0; since = now; }
    if (!plat::optFps) return;
    char t[16]; snprintf(t, sizeof t, "%d FPS", fps);
    gfx::rect(0, 0, 66, 20, 0x000000, 160);
    gfx::text(uiFont(14, true), t, 5, 0, 200, 20, fps >= 50 ? 0x60FF60 : fps >= 30 ? 0xFFE060 : 0xFF6060, 4, 255);
}
// ask for the pictures this object's animation shows next
static int fxOf(Obj* o) { int k = o->ink & 0xFF; return !gWorld || !o->effect ? 0 : k == 2 ? gfx::FX_INVERT : k == 11 ? gfx::FX_MONO : 0; }
static void streamAhead(Obj* o) {
    AnimDir* ad = o->raAnimDirOffset;
    if (!gfx::streaming() || !o->hasAnim || !ad || ad->frames.size() < 2 || o->raAnimNumberOfFrame == 0) return;
    int n = (int)ad->frames.size(), f = std::min(std::max(0, o->raAnimFrame), n - 1);
    if (o->streamDir != ad) { o->streamDir = ad; gfx::want(ad->frames.data() + f, n - f, false); if (f) gfx::want(ad->frames.data(), f, false); }
    const int fx = fxOf(o);
    if (fx) { int f8[8]; int m = std::min(n, 8); for (int k = 0; k < m; k++) f8[k] = ad->frames[(f + k) % n] + fx; gfx::want(f8, m, true); return; }
    int next[4]; for (int k = 0; k < 4; k++) next[k] = f + 1 + k < n ? ad->frames[f + 1 + k] : ad->frames[(f + 1 + k) % n];
    gfx::want(next, 4, true);
}
// Party select: the first pictures of every character's animation, so the big preview starts at once
static void streamSelect(Run* rh) {
    static int lastFrame = -1; bool entered = rh->frameIndex != lastFrame; lastFrame = rh->frameIndex;
    if (!entered || rh->frameIndex != 4 || !gfx::streaming()) return;
    OIDef* chr = nullptr;
    for (auto& kv : rh->app->ois) if (kv.second->type == 2 && kv.second->name == "character") { chr = kv.second; break; }
    if (!chr || !chr->anims) return;
    for (int k = 0; k < 4; k++)   // first picture of everyone, then the second...
        for (size_t a = 0; a < chr->anims->anims.size(); a++) if ((a == 0 || a >= 12) && chr->anims->anims[a])
            for (AnimDir* d : chr->anims->anims[a]->dirs) if (d && k < (int)d->frames.size()) gfx::want(&d->frames[k], 1, false);
}
static int gBackdrop = -1;   // battle background: the biggest single picture (almost 1 MB)
// While walking around: have the party's battle pictures ready before the next battle starts
// The first pass of a scene's events picks its background, its speaker, its text box: load those as well before the
// scene is shown, so that everything appears together.
static bool preloadShown(Run* rh) {
    std::vector<int> v; size_t sum = 0;
    auto take = [&](int h, size_t cap) { const ImgInfo* ii = h >= 0 && !gfx::ready(h) ? gfx::info(h) : nullptr; if (ii && sum + ii->sz <= cap) { sum += ii->sz; v.push_back(h); } };
    const int W = rh->app->w, H = rh->app->h;
    auto near = [&](Obj* o) { int a, b, c, d; rh->bbox(o, a, b, c, d); const bool fix = (o->def->oeFlags & 2048) != 0; const int x = fix ? 0 : rh->winX, y = fix ? 0 : rh->winY; return c > x - 200 && a < x + W + 200 && d > y - 200 && b < y + H + 200; };
    for (Obj* o : rh->objects) if (!o->dead && o->visible && o->shown && near(o)) take(o->img, 16u << 20);
    for (Obj* o : rh->objects) if (!o->dead && o->visible && o->shown && o->hasAnim && o->raAnimDirOffset && near(o)) for (int h : o->raAnimDirOffset->frames) take(h, rh->frameIndex == 5 ? 2u << 20 : 4u << 20);
    if (v.empty()) return false;
    gfx::preload(v); return true;
}
static void streamParty(Run* rh) {
    extern bool gInBattle;
    static int tick = 0;
    if (!gfx::streaming() || rh->frameIndex != 5 || gInBattle || ++tick % 60 || !gfx::streamIdle()) return;
    static OIDef* chr = nullptr;
    if (!chr) for (auto& kv : rh->app->ois) if (kv.second->type == 2 && kv.second->name == "character") { chr = kv.second; break; }
    if (!chr || !chr->anims) return;
    if (gBackdrop < 0) for (auto& g : rh->fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (gBackdrop < 0 && p.code == 9) {   // the one this frame's events create
        OIDef* d = rh->app->oi(p.cdpOi);
        if (d && d->type == 2 && d->name == "background" && d->anims) for (Anim* an : d->anims->anims) if (an) for (AnimDir* ad : an->dirs) if (ad && !ad->frames.empty() && gBackdrop < 0) gBackdrop = ad->frames[0];
    }
    if (gBackdrop >= 0) gfx::want(&gBackdrop, 1, true);
    size_t total = 0;
    for (int k = 1; k <= 8; k++) {
        char n[16]; snprintf(n, sizeof n, "slot %d", k);
        int v = counterVal(rh, n), a = v == 1 ? 0 : v + 10;   // the game's own numbering
        if (v <= 0 || a >= (int)chr->anims->anims.size() || !chr->anims->anims[a]) continue;
        for (AnimDir* d : chr->anims->anims[a]->dirs) if (d) {
            for (int h : d->frames) if (const ImgInfo* ii = gfx::info(h)) total += ii->sz;
            if (total > (28u << 20)) break;
            gfx::want(d->frames.data(), (int)d->frames.size(), false);
        }
    }
    // then what a battle shows at once: the attack buttons and the first two pictures of every effect. The rest of an
    // effect follows while it plays.
    static std::vector<int> ui;
    if (ui.empty()) {
        std::set<int> have; std::set<short> made;
        for (auto& g : rh->fr->groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) made.insert(p.cdpOi);
        auto take = [&](int h) { if (const ImgInfo* ii = gfx::info(h)) if (ii->sz < (400u << 10) && have.insert(h).second) ui.push_back(h); };
        for (int pass = 0; pass < 2; pass++) for (auto& kv : rh->app->ois) {
            OIDef* d = kv.second; if (!d || d->type != 2 || !d->anims) continue;
            const bool button = d->name == "button";
            if (button != (pass == 0) || (!button && !made.count((short)kv.first))) continue;
            if (d->name == "character" || d->name == "character 2" || d->name == "target" || d->name == "attack" || d->name == "foundchip") continue;
            for (Anim* an : d->anims->anims) if (an) for (AnimDir* ad : an->dirs) if (ad) for (size_t f = 0; f < ad->frames.size() && (button || f < 2); f++) take(ad->frames[f]);
        }
        size_t b = 0; for (int h : ui) b += gfx::info(h)->sz;
        LOG("battle pictures: %d, %.1f MB\n", (int)ui.size(), b / 1048576.0);
    }
    size_t room = gfx::cached() + total; const size_t limit = 56u << 20;
    std::vector<int> some;
    for (int h : ui) { if (gfx::ready(h)) continue; room += gfx::info(h)->sz; if (room > limit) break; some.push_back(h); }
    std::sort(some.begin(), some.end(), [](int a, int b) { return gfx::info(a)->off < gfx::info(b)->off; });
    gfx::want(some.data(), (int)some.size(), false);
}

// The PC version's screen effects (its "Perspective" objects, which the Android version left out): what the frame
// shows now, and the layer before which each one is applied
struct Warp { int layer, effect, dir; float zoom; int waves, pdir; };
// how far an object's "bars" transition is, 0..1 (1: over, or it has none)
static float fadeInOf(Obj* o) {
    if (!gWorld || !o->def->fadeInMs) return 1;
    if (!o->bornT) o->bornT = (int64_t)gfx::gRunTimer + 1;
    const int64_t t = (int64_t)gfx::gRunTimer + 1 - o->bornT;
    return t < 0 || t >= o->def->fadeInMs ? 1.0f : (float)t / o->def->fadeInMs;
}
static std::vector<Warp> pcWarps(Run* rh) {
    std::vector<Warp> w; if (!gWorld || !plat::optPcFx) return w;
    auto val = [&](const char* n, int k, double def) { Obj* o = findObj(rh, n, false); Value* v = o ? rh->objValue(o, k) : nullptr; return v ? v->getDouble() : def; };
    switch (rh->frameIndex) {
        case 5:   // the map: tilted; the glitched world: one of five, picked by the game
            if (counterOf(rh, "battle") != 0) break;
            if (counterOf(rh, "area") != 26) { w.push_back({4, 1, 1, 100, 0, 0}); break; }
            switch ((int)val("in", 4, 0)) {
                case 1: w.push_back({4, 0, 0, 600, 0, 0}); break;
                case 2: w.push_back({4, 1, 1, 900, 0, 1}); break;
                case 3: w.push_back({4, 2, 0, 100, 5, 0}); break;
                case 4: w.push_back({4, 2, 1, 100, 5, 0}); break;
                case 5: w.push_back({4, 0, 1, 600, 0, 0}); break;
            }
            break;
        case 8: w.push_back({3, 0, 0, 400, 0, 0}); break;    // the tunnels under the map
        case 10: w.push_back({3, 2, 0, 50, 3, 0}); break;
        case 11: w.push_back({3, 0, 1, 400, 0, 0}); break;
        case 35:   // Freddy in Space
            if (counterOf(rh, "area") == 2) { w.push_back({4, 0, 0, 200, 0, 0}); w.push_back({5, 2, 0, 10, 5, 0}); }
            w.push_back({7, 0, 0, (float)val("area 3", 0, 75), 0, 0});
            break;
        case 38: {   // foxy.exe: bends more the further you walk
            int a = counterOf(rh, "area");
            if (a == 3) w.push_back({5, 2, 1, 200, 4, 0});
            else if (a < 3) w.push_back({5, 0, 0, (float)val("trigger 2", 0, 10), 0, 0});
            break;
        }
    }
    return w;
}
void Run::draw() {
    if (ENVC("FNAF_TEXSTAT")) { static int lastT = 0, lastM = 0; int t = (int)SDL_GetTicks(); if (t - lastT >= 1000) { LOG("texstat f%d uploads/s %d\n", frameIndex, gfx::texMade - lastM); lastT = t; lastM = gfx::texMade; } }
    gfx::begin(fr ? fr->bg : 0);
    if (!fr) return;
    if (ENVC("FNAF_DRAWDBG")) { static int once = 0; if (once++ == atoi(ENVC("FNAF_DRAWDBG")) * (atoi(ENVC("FNAF_DRAWDBG")) > 1) + 120 * (atoi(ENVC("FNAF_DRAWDBG")) <= 1)) { LOG("draw: bg=%06x layers=%d bkd=%d win=%d,%d\n", fr->bg, (int)fr->layers.size(), (int)backdrops.size(), winX, winY);
        for (size_t L = 0; L < fr->layers.size(); L++) LOG("  layer %d vis=%d opt=%x coef=%.2f,%.2f\n", (int)L, L < layerVisible.size() ? (int)layerVisible[L] : -1, fr->layers[L].options, fr->layers[L].xCoef, fr->layers[L].yCoef);
        for (auto& b : backdrops) LOG("  bkd L%d %d,%d img=%d w=%d h=%d color=%06x info=%p\n", b.layer, b.x, b.y, b.img, b.w, b.h, b.color, b.img >= 0 ? (void*)gfx::info(b.img) : nullptr);
        for (Obj* o : objects) if (!o->dead && o->visible && o->shown) LOG("  obj %s L%d %d,%d img=%d info=%p blend=%d ink=%x\n", o->def->name.c_str(), o->layer, o->x, o->y, o->img, o->img >= 0 ? (void*)gfx::info(o->img) : nullptr, o->blend, o->ink); } }
    Obj* persp = nullptr;
    if (!gWorld) for (Obj* o : objects) if (o->type == 32 && !o->dead && o->visible && o->shown && o->layer < (int)layerVisible.size() && layerVisible[o->layer]) { persp = o; break; }
    if (persp && !gWorld && !ENVC("FNAF_NOPERSP")) gfx::beginCapture(fr->bg); else persp = nullptr;
    std::vector<Warp> warps = pcWarps(this);
    if (!warps.empty()) gfx::beginCapture(fr->bg);
    auto warpBefore = [&](int layer) { for (auto& w : warps) if (w.layer == layer) { gfx::warp(w.effect, w.dir, w.zoom, w.waves, w.pdir); w.layer = -1; } };
    static std::vector<Obj*> sorted; sorted.clear();
    for (Obj* o : objects) if ((!o->dead && o->visible && o->shown) || (!warps.empty() && o->def->name == "dir keypad")) sorted.push_back(o);
    for (Obj* g : ghosts) if (g->z >= 0) sorted.push_back(g);
    std::stable_sort(sorted.begin(), sorted.end(), [](Obj* a, Obj* b) { return a->z < b->z; });
    std::vector<std::vector<Obj*>> byLayer(std::max<size_t>(fr->layers.size(), 1) + 16);   // one pass instead of one per layer
    for (Obj* o : sorted) if (o->layer >= 0 && o->layer < (int)byLayer.size()) byLayer[o->layer].push_back(o);
    // a battle's background covers the whole map: nothing under it has to be drawn
    int firstLayer = 0; size_t firstObj = 0;
    extern bool gInBattle;
    if (gWorld && frameIndex == 5 && gInBattle && warps.empty())
        for (int L = (int)fr->layers.size() - 1; L >= 0 && !firstObj && !firstLayer; L--)
            for (size_t k = byLayer[L].size(); k-- > 0;) {
                Obj* o = byLayer[L][k];
                if (o->type != 2 || o->dead || !o->visible || !o->shown || o->img < 0 || o->blend || o->angle != 0 || (o->ink & 0xFF) == 9 || fadeInOf(o) < 1 || (L < (int)layerVisible.size() && !layerVisible[L])) continue;
                const ImgInfo* ii = gfx::info(o->img); if (!ii || ii->tf != 3 || ii->w < app->w || ii->h < app->h || o->scaleX != 1 || o->scaleY != 1) continue;
                const bool fix = (o->def->oeFlags & 2048) != 0; const int x0 = o->x - ii->hx - (fix ? 0 : winX), y0 = o->y - ii->hy - (fix ? 0 : winY);
                if (x0 <= 0 && y0 <= 0 && x0 + ii->w >= app->w && y0 + ii->h >= app->h && gfx::ready(o->img + fxOf(o))) { firstLayer = L; firstObj = k; break; }
            }
    if (ENVC("FNAF_OCCLOG")) { static int c = 0; if (c++ % 60 == 0) LOG("covered: layer %d object %d\n", firstLayer, (int)firstObj); }
    // the CRT filter goes under the on-screen joystick's layer (the minigame picture only)
    int crtLayer = -1;
    if (plat::optCRT) for (Obj* o : objects) if (!o->dead && o->def->name == "vjoy_dpad.Active") { crtLayer = o->layer; break; }
    bool crtDone = false;
    for (size_t L = (size_t)firstLayer; L < fr->layers.size(); L++) {
        if (!warps.empty()) warpBefore((int)L);
        if ((int)L == crtLayer && !crtDone) { drawCRT(this); crtDone = true; }
        if (L < layerVisible.size() && !layerVisible[L]) continue;
        if (const char* hl = ENVC("FNAF_HIDELAYER")) if (atoi(hl) == (int)L) continue;
        LayerDef& ld = fr->layers[L];
        float ox = (ld.options & 1) ? winX * ld.xCoef : (float)winX;
        float oy = (ld.options & 2) ? winY * ld.yCoef : (float)winY;
        const size_t skip = (int)L == firstLayer ? firstObj : 0;
        if (!skip) for (auto& b : backdrops) {
            if (b.layer != (int)L) continue;
            if (b.tile && b.img >= 0) {
                const ImgInfo* ii = gfx::info(b.img);
                int bx = b.x - (int)ox, by = b.y - (int)oy;
                if (ii && ii->w > 0 && ii->h > 0 && bx < app->w && by < app->h && bx + b.w > 0 && by + b.h > 0) {
                    int x0 = std::max(bx, 0), y0 = std::max(by, 0), x1 = std::min(bx + b.w, app->w), y1 = std::min(by + b.h, app->h);
                    gfx::clip(x0, y0, x1 - x0 + 1, y1 - y0 + 1);   // one more: the clip area is cut to whole screen pixels and left a dark line
                    for (int ty = by + ((y0 - by) / ii->h) * ii->h; ty < y1; ty += ii->h)
                        for (int tx = bx + ((x0 - bx) / ii->w) * ii->w; tx < x1; tx += ii->w)
                            gfx::image(b.img, tx + ii->hx, ty + ii->hy, 1, 1, 0, b.alpha, 0xFFFFFF, b.add);
                    gfx::noclip();
                }
                continue;
            }
            if (b.x - ox >= app->w || b.y - oy >= app->h || b.x - ox + b.w <= 0 || b.y - oy + b.h <= 0) continue;   // off screen
            if (b.img >= 0 && gWorld) gfx::imageSnap(b.img, b.x - (int)ox + (gfx::info(b.img) ? gfx::info(b.img)->hx : 0), b.y - (int)oy + (gfx::info(b.img) ? gfx::info(b.img)->hy : 0), b.alpha, b.add);
            else if (b.img >= 0) gfx::image(b.img, b.x - ox + (gfx::info(b.img) ? gfx::info(b.img)->hx : 0), b.y - oy + (gfx::info(b.img) ? gfx::info(b.img)->hy : 0), 1, 1, 0, b.alpha, 0xFFFFFF, b.add);
            else gfx::rect(b.x - (int)ox, b.y - (int)oy, b.w, b.h, b.color, b.alpha);
        }
        for (size_t bi = skip; bi < byLayer[L].size(); bi++) {
            Obj* o = byLayer[L][bi];
            if (gWorld && !warps.empty() && o->def->name == "dir keypad") warpBefore((int)L + 1);   // the joystick stays straight
            if (o->dead || !o->visible || !o->shown) continue;
            gfx::dbgName = o->def->name.c_str();
            if (ex.open && frameIndex == OPT_FRAME && L == 3) continue;   // Extra Options replaces the Options items
            if (o == persp) {
                float fB = 150.0f / 768.0f;
                if (o->ext) fB = o->ext->expression(this, 0).getInt() / (float)app->h;
                gfx::panorama(fB);
                continue;
            }
            int op = 255 - o->blend;
            if (!ghosts.empty() && !o->oil) op = (int)(op * std::max<int64_t>(0, o->def->fadeOutMs - ghostT(o)) / o->def->fadeOutMs);
            if (op <= 0) continue;
            bool indep = (o->def->oeFlags & 2048) != 0;
            float x = o->x - (indep ? 0 : ox), y = o->y - (indep ? 0 : oy);
            bool add = (o->ink & 0xFF) == 9;
            uint32_t rgb = 0xFFFFFF;
            if (o->ink & 0x1000) { uint32_t p = (uint32_t)o->inkParam; rgb = ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF); if ((p & 0xFFFFFF) == 0) rgb = 0xFFFFFF; }   // FNaF World leaves the colour part 0: no tint
            switch (o->type) {
                case 2: case 44:
                    if (gWorld && (plat::optHideStick || ENVC("FNAF_HIDESTICK")) && (isStickPart(o) || o->def->name == "map button")) break;   // hidden on-screen joystick
                    if (o->img >= 0) {
                        int img = o->img + fxOf(o);
                        extern bool gInBattle;
                        if (gWorld && gInBattle) streamAhead(o);   // also what is about to slide in from the side
                        if (const ImgInfo* ii = gfx::info(o->img)) {   // skip pictures that are entirely off screen
                            float sx = fabsf(o->scaleX), sy = fabsf(o->scaleY);
                            float r = (o->angle != 0) ? (ii->w * sx + ii->h * sy) : 0;
                            float x0 = r ? x - r : x - ii->hx * sx, y0 = r ? y - r : y - ii->hy * sy;
                            float x1 = r ? x + r : x0 + ii->w * sx, y1 = r ? y + r : y0 + ii->h * sy;
                            if (x1 <= 0 || y1 <= 0 || x0 >= app->w || y0 >= app->h) break;
                        }
                        if (gWorld && gfx::streaming()) {
                            if (gInBattle) if (const ImgInfo* bi = gfx::info(img)) if (bi->sz > (600u << 10)) gBackdrop = img;   // most battles in a row share it
                            if (!gInBattle) streamAhead(o);
                            if (frameIndex == 5 && loopCount - o->drawnLoop > 2) o->drawnImg = -1;   // it was hidden: its last picture may be someone else
                            o->drawnLoop = loopCount;
                            // next picture still being read: keep the last one for a moment instead of stopping the game
                            if (o->hasAnim && !gfx::ready(img) && o->drawnImg >= 0 && o->lateFrames < 20 && gfx::ready(o->drawnImg)
                                && (frameIndex != 4 || o->drawnDir == o->raAnimDirOffset)) { gfx::want(&img, 1, true); img = o->drawnImg; o->lateFrames++; }
                            // first appearance in a battle (an effect, a button) or in a list of icons: a few frames late is better than a stop
                            else if ((gInBattle || frameIndex == 4 || frameIndex == 7 || frameIndex == 12) && o->hasAnim && !gfx::ready(img) && o->drawnImg < 0 && o->lateFrames < 10 && gfx::info(img) && gfx::info(img)->sz < (400u << 10)) { gfx::want(&img, 1, true); o->lateFrames++; break; }
                            else { o->drawnImg = img; o->drawnDir = o->raAnimDirOffset; o->lateFrames = 0; }   // party select: never the previous character's picture
                        }
                        if (gWorld && frameIndex == 5 && o->def->name == "cavemask") {   // the light follows Freddy when the camera stops at the edge of the mine
                            if (Obj* h = findObj(this, "8bit hitbox", false)) {
                                const ImgInfo* mi = gfx::info(img); const int mw = mi ? mi->w : app->w, mh = mi ? mi->h : app->h;
                                const int dx = h->x - winX - app->w / 2, dy = h->y - winY - app->h / 2;
                                if ((dx || dy) && abs(dx) < app->w && abs(dy) < app->h) {
                                    x += dx; y += dy;
                                    const int l = (int)x - (mi ? mi->hx : 0), t = (int)y - (mi ? mi->hy : 0);
                                    if (l > 0) gfx::rect(0, 0, l, app->h, 0, op);
                                    if (l + mw < app->w) gfx::rect(l + mw, 0, app->w - l - mw, app->h, 0, op);
                                    if (t > 0) gfx::rect(std::max(l, 0), 0, mw, t, 0, op);
                                    if (t + mh < app->h) gfx::rect(std::max(l, 0), t + mh, mw, app->h - t - mh, 0, op);
                                }
                            }
                        }
                        if (const float in = fadeInOf(o); in < 1) {   // the battle's background comes in as bars, from both sides in turn
                            const int n = std::max(1, o->def->fadeInBars);
                            for (int k = 0; k < n; k++) {
                                const int y0 = k * app->h / n, y1 = (k + 1) * app->h / n, dx = (int)lroundf((1 - in) * app->w) * (k & 1 ? 1 : -1);
                                gfx::clip(0, y0, app->w, y1 - y0); gfx::image(img, x + dx, y, o->scaleX, o->scaleY, o->angle, op, rgb, add);
                            }
                            gfx::noclip();
                            break;
                        }
                        gfx::image(img, x, y, o->scaleX, o->scaleY, o->angle, op, rgb, add);
                    }
                    break;
                case 3:
                    gfx::text(o->textFont, o->text, (int)x, (int)y, o->boxW, o->boxH, o->textColor, o->textFlags & 0xF, op);
                    if (frameIndex == 1 && plat::optCredit && o->def->name == "copyright.String") {   // port credit, top-right of the title screen
                        gfx::text(o->textFont, "Ported by Nox", 1000 - o->boxW, 16, o->boxW, o->boxH, o->textColor, o->textFlags & 0xF, op);
                        gfx::text(o->textFont, (std::string("V ") + PORT_VERSION).c_str(), 1000 - o->boxW, 16 + o->boxH * 2 / 3, o->boxW, o->boxH, o->textColor, o->textFlags & 0xF, op);
                    }
                    break;
                case 7: {
                    OIDef* d = o->def;
                    std::string s;
                    if (o->cval.t == Value::DBL) s = fmt_double(o->cval.d); else s = std::to_string(o->cval.getInt());
                    if (d->dtype == 1 && !d->cframes.empty()) {
                        int tw = 0, th = 0;
                        std::vector<int> imgs;
                        for (char ch : s) {
                            int idx = -1;
                            if (ch >= '0' && ch <= '9') idx = ch - '0'; else if (ch == '-') idx = 10; else if (ch == '+') idx = 11; else if (ch == '.') idx = 12; else if (ch == 'e') idx = 13;
                            if (idx >= 0 && idx < (int)d->cframes.size() && d->cframes[idx] >= 0) { imgs.push_back(d->cframes[idx]); auto* ii = gfx::info(d->cframes[idx]); if (ii) { tw += ii->w; th = std::max(th, ii->h); } }
                        }
                        float cx = x - tw;
                        // FNaF World's victory box puts its numbers flush against the box border on this screen size;
                        // pull them in a little so they sit inside the box
                        if (gWorld && frameIndex == 5 && (d->name == "exp earned" || d->name == "tokens")) { cx -= 16; y -= 8; }
                        for (int h : imgs) { auto* ii = gfx::info(h); if (!ii) continue; if (gWorld) gfx::image(h, cx + ii->hx, y - th + ii->hy, 1, 1, 0, op, 0xFFFFFF, false); /* top-left at the rectangle, like the runtime */ else gfx::image(h, cx + ii->hx, y - th + ii->hy, 1, 1, 0, op, 0xFFFFFF, false); cx += ii->w; }
                    } else if (d->dtype == 4 && !d->cframes.empty()) {
                        int n = (int)d->cframes.size();
                        double v = o->cval.getDouble(), mn = o->cmin, mx = o->cmax;
                        int idx = mx > mn ? (int)((v - mn) * (n - 1) / (mx - mn) + 0.5) : 0;
                        idx = std::max(0, std::min(n - 1, idx));
                        if (d->cframes[idx] >= 0) gfx::image(d->cframes[idx], x, y, 1, 1, 0, op, 0xFFFFFF, false);
                    } else if (d->dtype == 2 || d->dtype == 3) {
                        double v = o->cval.getDouble(), mn = o->cmin, mx = o->cmax;
                        double f = mx > mn ? std::max(0.0, std::min(1.0, (v - mn) / (mx - mn))) : 0;
                        int w = o->boxW, h = o->boxH;
                        if (gWorld) {   // FNaF World: bars are anchored at their top-left corner and sized by the object
                            int bw = d->ccx > 0 ? d->ccx : w, bh = d->ccy > 0 ? d->ccy : h;
                            if (d->dtype == 3) { int fw = (int)lround(bw * f); if (d->dflags & 0x100) gfx::rect((int)x + bw - fw, (int)y, fw, bh, d->cColor1, op); else gfx::rect((int)x, (int)y, fw, bh, d->cColor1, op); }
                            else { int fh = (int)lround(bh * f); gfx::rect((int)x, (int)y + bh - fh, bw, fh, d->cColor1, op); }
                        } else if (d->dtype == 3) gfx::rect((int)x - w, (int)y - h, (int)(w * f), h, d->cColor1, op);
                        else { int hh = (int)(h * f); gfx::rect((int)x - w, (int)y - hh, w, hh, d->cColor1, op); }
                    } else if (d->dtype == 5) {
                        gfx::text(d->font, s, (int)x - o->boxW, (int)y - o->boxH, o->boxW, o->boxH, d->cColor1, 2, op);
                    }
                    break;
                }
                default:
                    if (o->ext && o->ext->draws()) o->ext->draw(this);
                    break;
            }
        }
    }
    for (auto& w : warps) if (w.layer >= 0) { gfx::warp(w.effect, w.dir, w.zoom, w.waves, w.pdir); w.layer = -1; }   // below no layer at all
    if (!crtDone) drawCRT(this);
    if (frameIndex == OPT_FRAME && !gWorld) drawBindMenu(this);
    drawMenuCursor(this);
    if (plat::cursorVisible()) {
        gfx::rect(plat::cursorX() - 6, plat::cursorY() - 1, 13, 3, 0xFFFFFF, 220);
        gfx::rect(plat::cursorX() - 1, plat::cursorY() - 6, 3, 13, 0xFFFFFF, 220);
    }
    if (gWorld && frameIndex == 2 && plat::optCredit) {   // port credit, top-right of the title screen
        gfx::text(uiFont(16, true), "Ported by Nox", app->w - 310, 6, 300, 22, 0xFFFFFF, 2, 230);
        gfx::text(uiFont(14, false), (std::string("Update 4 (v") + PORT_VERSION + ")").c_str(), app->w - 310, 26, 300, 20, 0xDDDDDD, 2, 230);
    }
    if (gWorld && fr->fadeInMs && timer < fr->fadeInMs) {   // the scene comes out of black
        const float k = (float)timer / fr->fadeInMs;
        if (fr->fadeInDoor) { const int w = (int)((1 - k) * app->w / 2); gfx::rect(0, 0, w, app->h, 0, 255); gfx::rect(app->w - w, 0, w, app->h, 0, 255); }
        else gfx::rect(0, 0, app->w, app->h, 0, (int)((1 - k) * 255));
    }
    if (!vo.open) drawPause(this);
    drawVitaUI(this);
    if (gWorld) drawFps();
}

// ------------------------------------------------------------ PC animations (FNaF World, data tool --pc)
// pcanim.map lists the PC version's animations of a few objects, with their pictures already in images.pak.
// An animation direction is replaced only if its first picture has the same size and hot spot as the Android one,
// so the objects stay where the game's events expect them.
struct PcSwap { AnimDir* dir; AnimDir android, pc; };
static std::vector<PcSwap> gPcSwap;
bool havePcAnims() { return !gPcSwap.empty(); }
void setPcAnims(bool on) { for (auto& w : gPcSwap) *w.dir = on ? w.pc : w.android; }
// Switching while the game runs: everything on screen carries on from the same point of its animation
static void switchPcAnims(Run* rh) {
    std::map<AnimDir*, int> before; for (auto& w : gPcSwap) before[w.dir] = (int)w.dir->frames.size();
    setPcAnims(plat::optPcAnim);
    for (Obj* o : rh->objects) {
        AnimDir* ad = o->raAnimDirOffset; auto it = before.find(ad);
        if (!ad || it == before.end() || ad->frames.empty()) continue;
        int was = std::max(1, it->second), nf = (int)ad->frames.size();
        bool ended = o->raAnimNumberOfFrame == 0 && was > 1;   // played to its end: stays on the last picture
        o->raAnimFrame = ended ? nf - 1 : std::min(nf - 1, o->raAnimFrame * nf / was);
        if (o->raAnimFrameForced) { o->raAnimFrameForced = std::min(o->raAnimFrameForced, nf); o->raAnimFrame = o->raAnimFrameForced - 1; }
        o->raAnimNumberOfFrame = ended || (nf == 1 && ad->minSpeed == 0) ? 0 : nf;
        o->raAnimRepeatLoop = ad->repeatFrame; if (!o->raAnimRepeat != !ad->repeat) o->raAnimRepeat = ad->repeat;
        o->raAnimMinSpeed = ad->minSpeed; o->raAnimMaxSpeed = ad->maxSpeed; o->raAnimDeltaSpeed = ad->maxSpeed - ad->minSpeed;
        o->raAnimDelta = ad->minSpeed; o->raAnimSpeed = -1; o->streamDir = nullptr;
        o->setImage(ad->frames[o->raAnimFrame]);
    }
}
// pctext.map: the PC version's dialogue. The events are the same in both versions, so the texts are matched by order.
static std::map<int, std::vector<std::string>> gPcText;
static void loadPcText() {
    std::vector<uint8_t> m = readFile(data_path("pctext.map"));
    if (m.size() < 8 || memcmp(m.data(), "FWPT", 4)) return;
    size_t p = 8; auto u16 = [&]() { int v = p + 1 < m.size() ? m[p] | m[p + 1] << 8 : 0; p += 2; return v; };
    for (int n = m[6] | m[7] << 8; n > 0 && p < m.size(); n--) {
        auto& v = gPcText[m[p++]];
        for (int k = u16(); k > 0 && p < m.size(); k--) { size_t l = u16(); l = std::min(l, m.size() - std::min(p, m.size())); v.emplace_back((const char*)m.data() + p, l); p += l; }
    }
}
bool havePcText() { return !gPcText.empty(); }
void applyPcText(int frame, std::vector<Group>& G) {
    if (!plat::optPcText) return;
    auto it = gPcText.find(frame); if (it == gPcText.end()) return;
    std::vector<std::string*> t;
    for (auto& g : G) for (auto& a : g.a) if (a.code == (88 << 16 | 3) && !a.p.empty() && !a.p[0].exp.toks.empty()) {
        auto& k = a.p[0].exp.toks; size_t n = k.size(); while (n && k[n - 1].code == 0) n--;
        if (n == 1 && k[0].code == 262143) t.push_back(&k[0].s);
    }
    bool ok = t.size() == it->second.size();
    if (ok) for (size_t i = 0; i < t.size(); i++) *t[i] = it->second[i];
    LOG("pctext.map: frame %d, %d texts %s\n", frame, (int)t.size(), ok ? "replaced" : "do not match");
}

// ------------------------------------------------------------ the two scenes only the PC version has
// The intro (played before the title screen) and the scene after Chica's Magic Rainbow. The Android data has neither, so
// the port plays them itself, with the pictures, texts and sounds the data tool takes from the player's PC .exe (pcscene.map).
int iniGetInt(const std::string&, const std::string&, const std::string&);
void iniPutInt(const std::string&, const std::string&, const std::string&, int);
static struct PcScenes {
    std::map<std::string, std::vector<int>> pics; std::vector<std::string> text, room;
    int kind = 0, next = 0;          // 1 intro, 2 ending, 3 the house; the frame that follows
    int tick = 0, stage = 0, hint = 0, walk = 0; int64_t acc = 0;
    int count = 0, side = 0, box = -1;                                          // intro
    int cool = 0, part = 0, t2 = 0, idle = 0, dark = 0, eyes = -1, body = 0, partTick = 0; bool said1 = false, said2 = false;   // ending; dark: 0 off, 1 flickers, 2 on
    std::string line, shown;
} pcs;
bool havePcScenes() { return !pcs.pics.empty(); }
static void loadPcScenes() {
    std::vector<uint8_t> m = readFile(data_path("pcscene.map"));
    if (m.size() < 8 || memcmp(m.data(), "FWPS", 4)) return;
    size_t p = 8; int n = m[6] | (m[7] << 8);
    auto u8 = [&]() { return p < m.size() ? m[p++] : 0; };
    auto u16 = [&]() { int v = u8(); return v | (u8() << 8); };
    auto str = [&](size_t len) { len = std::min(len, m.size() - p); std::string s((const char*)m.data() + p, len); p += len; return s; };
    for (int i = 0; i < n && p < m.size(); i++) {
        std::string name = str(u8()); int kind = u8(), cnt = u16();
        for (int k = 0; k < cnt; k++) { if (kind == 0) { int lo = u16(); pcs.pics[name].push_back(lo | (u16() << 16)); } else (name == "room.text" ? pcs.room : pcs.text).push_back(str(u16())); }
    }
    for (const char* need : {"intro.line1", "intro.line2", "intro.line3", "intro.line4", "intro.line5", "intro.box", "intro.dot", "ending.top", "ending.bottom",
                             "ending.side", "ending.work", "ending.look", "ending.down", "ending.dark", "ending.white", "ending.eyes"})
        if (pcs.pics[need].empty() || pcs.text.empty()) { pcs.pics.clear(); break; }
    LOG("pcscene.map: %d pictures lists, %d lines\n", (int)pcs.pics.size(), (int)pcs.text.size());
}
// the PC's clock ending: its five lines replace the Android version's joke
bool pcClockEnding() { return plat::optPcEnd && !pcs.pics["clock.line1"].empty(); }
static void applyPcClock(App* app) {
    static std::map<AnimDir*, std::vector<int>> own;
    const bool on = pcClockEnding();
    FrameDef f; std::set<short> ois; if (!app->loadFrame(28, f)) return;
    for (auto& lo : f.los) ois.insert(lo.oiHandle);
    for (auto& g : f.groups) for (auto& a : g.a) for (auto& p : a.p) if (p.code == 9) ois.insert(p.cdpOi);
    for (short oi : ois) { OIDef* d = app->oi(oi); if (!d || d->name != "Active" || !d->anims) continue;
        static const int A[5] = {0, 12, 13, 14, 15};
        for (int k = 0; k < 5; k++) if (A[k] < (int)d->anims->anims.size() && d->anims->anims[A[k]]) for (AnimDir* ad : d->anims->anims[A[k]]->dirs) if (ad) {
            if (!own.count(ad)) own[ad] = ad->frames;
            ad->frames = on ? pcs.pics["clock.line" + std::to_string(k + 1)] : own[ad];
        } }
}
static void pcSceneRead(const char* prefix) {
    for (auto& kv : pcs.pics) if (kv.first.rfind(prefix, 0) == 0) gfx::want(kv.second.data(), (int)kv.second.size(), false);
}
// called between two frames: true when a scene comes first
static bool pcSceneBegin(Run* rh, int from, int next, int& redirect) {
    if (!gWorld) return false;
    static bool booted = false;
    int kind = 0;
    if (next == 2 && !booted) {
        booted = true;
        if (from < 2 && havePcScenes() && (plat::optPcIntro == 2 || (plat::optPcIntro == 1 && !iniGetInt("info", "info", "first")))) kind = 1;
    }
    if (next == 44 && from == 42) {   // Chica's Magic Rainbow is beaten. The PC version records it in this scene, the Android version never does
        std::string slot = "fnafw" + std::to_string(gSlot);
        iniPutInt(slot, "fnafw", "beatgame7", 1); iniPutInt(slot, "fnafw", "resetpos", 1); iniPutInt("info", "info", "beatgame7", 1);
        if (havePcScenes() && plat::optPcEnd) kind = 2;
    }
    if (from == 5 && next == 0) {   // the house in Fazbear Hills: the Android version has the door (off the map) but not the room
        pcs.next = 5; rh->setGlobalCounter("in room", 1);
        if (havePcScenes() && !pcs.room.empty()) kind = 3; else { redirect = 5; return false; }
        next = 5;
    }
    if (!kind) return false;
    auto room = pcs.room; auto pics = pcs.pics; auto text = pcs.text;
    pcs = PcScenes(); pcs.room = room; pcs.pics = pics; pcs.text = text; pcs.kind = kind; pcs.next = next;
    snd::stopAll();
    if (kind == 1) { iniPutInt("info", "info", "first", 1); pcSceneRead("intro."); snd::play(150, 1, 0, 100); }
    else pcSceneRead("ending.");
    LOG("PC scene %d\n", kind);
    return true;
}
static bool pcIntroStep() {   // one 60 Hz step; false = over. Numbers are the PC version's
    auto& s = pcs;
    s.tick++;
    if (s.tick == 120) { s.stage = 1; s.box = 0; }
    if (s.stage > 0 && ++s.count > 500) { s.count = 0; s.stage++; s.box = 0; if (s.stage > 5) return false; }
    if (s.box >= 0) s.box++;
    if (s.tick % 200 == 0) s.side ^= 1;
    return true;
}
static bool pcEndingStep() {
    auto& s = pcs;
    s.tick++;
    if (s.shown.size() < s.line.size()) { if (s.tick % 4 == 0) { s.shown = s.line.substr(0, s.shown.size() + 1); s.cool = 0; } }
    else if (s.stage <= (int)s.text.size() && ++s.cool == 200) {
        s.shown.clear(); s.line.clear();
        if (s.stage < (int)s.text.size()) s.line = s.text[s.stage];
        s.stage++;
        if (s.line.empty()) { s.part = 1; s.stage = (int)s.text.size() + 1; }   // the last one is empty: he is done talking
    }
    if (s.tick % 300 == 0) s.idle = rand() % 2;
    if (s.part == 1) {
        s.t2++;
        if (s.t2 == 100) s.dark = 1;
        if (s.t2 == 150) s.dark = 2;
        if (s.t2 == 300) { snd::play(286, 8, 1, 100); s.eyes = 0; }
        if (s.eyes >= 0) s.eyes++;
        if (s.t2 > 500 && !s.said1 && !snd::soundPlaying(286)) { s.said1 = true; s.eyes = -1; snd::play(288, 8, 1, 100); }
        if (s.t2 > 1000 && s.said1 && !s.said2 && !snd::soundPlaying(288)) { s.said2 = true; s.part = 2; s.dark = 1; }
    } else if (s.part == 2) {
        s.partTick++; s.body++;
        if (s.partTick == 30) s.dark = 0;
        if (s.partTick >= 600) return false;
    }
    return true;
}
static bool pcRoomStep() {   // he works and talks now and then; walk down to leave
    using namespace plat;
    auto& s = pcs; s.tick++;
    const bool gone = iniGetInt("info", "info", "beatgame7") != 0;   // after Chica's Magic Rainbow nobody is talking any more
    if (gone) s.part = 2;
    if (s.shown.size() < s.line.size()) { if (s.tick % 6 == 0) { s.shown = s.line.substr(0, s.shown.size() + 1); s.cool = 0; snd::play(153, 0, 1, -1); } }
    else if (!gone && s.stage <= (int)s.room.size() && ++s.cool == 200) { s.shown.clear(); s.line = s.stage < (int)s.room.size() ? s.room[s.stage] : ""; s.stage++; s.cool = 0; }
    if (s.tick % 300 == 0) s.idle = rand() % 2;
    if ((pad_.down || (mouseDown() && mouseY() > 300)) && s.tick % 6 == 0) s.walk += 10;
    return s.walk < 70;
}
static void pcSceneDraw(App* app) {
    auto& s = pcs;
    auto pic = [&](const char* n, int f) -> int { auto& v = s.pics[n]; return v[std::max(0, std::min(f, (int)v.size() - 1))]; };
    auto put = [&](int img, int x, int y) { gfx::image(img, (float)x, (float)y, 1, 1, 0, 255, 0xFFFFFF, false); };
    if (s.kind == 1) {
        gfx::begin(0);
        if (s.stage > 0) {
            static const char* L[5] = {"intro.line1", "intro.line2", "intro.line3", "intro.line4", "intro.line5"};
            put(pic(L[std::min(s.stage, 5) - 1], 0), 169, 119);
            int f = s.box / 10; if (s.box >= 0 && f < (int)s.pics["intro.box"].size()) put(pic("intro.box", f), 59, 25);   // a black box that fades away in blocks
        }
        int dx = s.side ? 5 : 0; put(pic("intro.dot", 0), 374 + dx, 307); put(pic("intro.dot", 0), 408 + dx, 307);
    } else {
        gfx::begin(0xC0C0C0);
        if (s.kind == 3 && !s.pics["room.exit"].empty()) put(s.pics["room.exit"][0], 403, 501);
        put(pic("ending.top", 0), -2, -5); put(pic("ending.bottom", 0), -2, 449); put(pic("ending.bottom", 0), 517, 450);
        put(pic("ending.side", 0), -2, 27); put(pic("ending.side", 0), 775, 14);
        gfx::text(24, s.shown, 35, 35, 727, 151, 0xFFFFFF, 0, 255);
        put(s.part == 2 ? pic("ending.down", s.kind == 3 ? 99 : s.body / 50) : s.idle ? pic("ending.look", 0) : pic("ending.work", (s.tick / 20) % (int)s.pics["ending.work"].size()), 277, 95);
        if (s.dark == 2 || (s.dark == 1 && (s.tick / 3) % 2 == 0)) put(pic("ending.dark", 0), 0, 0);
        put(pic("ending.white", (s.tick / 20) % (int)s.pics["ending.white"].size()), 408, 388 + s.walk);
        if (s.eyes >= 0) { int f = pic("ending.eyes", s.eyes / 2); put(f, 580, 73); put(f, 624, 73); }
    }
    if (s.hint > 0) gfx::text(uiFont(14, false), "START  skip", app->w - 130, app->h - 26, 120, 20, 0x808080, 2 | 4, 255);
}
// one pass of the main loop while a scene plays; true when it is over
static bool pcSceneRun(App* app, int64_t dt) {
    using namespace plat;
    if (pcs.tick == 0) pcs.hint = 240;
    if (anyPadHeld(pad_) || mouseClicked()) pcs.hint = 180;
    bool over = pad_.start && !prevPad.start;
    pcs.acc += dt * 60;
    for (int k = 0; k < 6 && pcs.acc >= 1000 && !over; k++) { pcs.acc -= 1000; if (pcs.hint > 0) pcs.hint--; over = !(pcs.kind == 1 ? pcIntroStep() : pcs.kind == 3 ? pcRoomStep() : pcEndingStep()); }
    pcSceneDraw(app); drawFps(); gfx::end();
    if (over) { pcs.kind = 0; snd::stopAll(); }
    return over;
}
static int applyPcAnims(App* app) {
    std::vector<uint8_t> m = readFile(data_path("pcanim.map"));
    if (m.size() < 8 || memcmp(m.data(), "FWPM", 4)) return 0;
    size_t p = 8; int nobj = m[6] | (m[7] << 8), replaced = 0;
    auto u8 = [&]() { return p < m.size() ? m[p++] : 0; };
    auto u16 = [&]() { int v = u8(); return v | (u8() << 8); };
    auto s16 = [&]() { return (int)(int16_t)u16(); };
    auto u32 = [&]() { uint32_t v = u16(); return v | ((uint32_t)u16() << 16); };
    std::map<std::string, std::vector<OIDef*>> byName;   // active objects by name, in file order
    std::vector<OIDef*> all; for (auto& kv : app->ois) all.push_back(kv.second);
    std::sort(all.begin(), all.end(), [](OIDef* a, OIDef* b) { return a->handle < b->handle; });
    for (OIDef* d : all) if (d->type == 2) byName[d->name].push_back(d);
    for (int i = 0; i < nobj && p < m.size(); i++) {
        int nl = u8(); std::string name((const char*)m.data() + p, std::min((size_t)nl, m.size() - p)); p += nl;
        int occ = u8(), na = u16();
        OIDef* d = nullptr; auto it = byName.find(name);
        if (it != byName.end() && occ < (int)it->second.size()) d = it->second[occ];
        for (int a = 0; a < na; a++) {
            int an = u16(), nd = u8();
            for (int k = 0; k < nd; k++) {
                int dir = u8(), mn = u8(), mx = u8(), rep = s16(), repf = s16(), nf = u16();
                std::vector<int> fr(nf); for (int f = 0; f < nf; f++) fr[f] = (int)u32();
                if (!d || !d->anims || an >= d->anims->nAnim || !d->anims->exists[an] || dir > 31) continue;
                AnimDir* ad = d->anims->anims[an]->dirs[dir];
                if (!ad || ad->frames.empty() || fr.empty() || ad->frames[0] < 0) continue;
                const ImgInfo* x = gfx::info(ad->frames[0]); const ImgInfo* y = gfx::info(fr[0]);
                if (!x || !y || x->w != y->w || x->h != y->h || x->hx != y->hx || x->hy != y->hy) continue;
                AnimDir pc = *ad; pc.frames = fr; pc.minSpeed = mn; pc.maxSpeed = mx; pc.repeat = rep; pc.repeatFrame = repf;
                gPcSwap.push_back({ad, *ad, pc});
                replaced++;
            }
        }
    }
    LOG("pcanim.map: %d animation directions from the PC version\n", replaced);
    return replaced;
}

// ------------------------------------------------------------ main
void touchReset();

int main(int argc, char** argv) {
#ifdef __vita__
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    sceIoMkdir("ux0:data/fnafworld", 0777);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    {   // game data: ux0:data/fnafworld/game/ (copied by the user), else inside the VPK
        FILE* t = fopen("ux0:data/fnafworld/game/game.ccn", "rb");
        if (t) { fclose(t); DATA_DIR_S = "ux0:data/fnafworld/game/"; }
    }
#else
    if (ENVC("FNAF_DATA")) DATA_DIR_S = ENVC("FNAF_DATA");
    if (ENVC("FNAF_SAVE")) SAVE_DIR_S = ENVC("FNAF_SAVE");
    if (ENVC("FNAF_FONTS")) FONT_DIR_S = ENVC("FNAF_FONTS");
#endif
    if (ENVC("FNAF_HEADLESS")) { SDL_setenv("SDL_VIDEODRIVER", "dummy", 1); SDL_setenv("SDL_AUDIODRIVER", "dummy", 1); }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) < 0) { LOG("SDL init: %s\n", SDL_GetError()); return 1; }
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) { plat::pad = SDL_GameControllerOpen(i); break; }
    App* app = new App();
    if (!app->load(data_path("game.ccn"))) {
        LOG("load failed\n");
        gfx::init(1024, 768, 960, 544);
        for (int i = 0; i < 60 * 60 && !plat::quitRequested(); i++) {
            plat::pollInput();
            if (plat::pad_.start) break;
            gfx::begin(0);
            gfx::rect(0, 0, 1024, 768, 0, 255);
            namespace G = gfx;
            G::text(-1, "Game data not found.", 0, 300, 1024, 60, 0xFFFFFF, 1, 255);
            G::text(-1, "Copy the game folder to ux0:data/fnafworld/game/", 0, 370, 1024, 60, 0xCCCCCC, 1, 255);
            G::text(-1, "(see README). Press START to exit.", 0, 420, 1024, 60, 0x999999, 1, 255);
            G::end();
        }
        SDL_Quit();
#ifdef __vita__
        sceKernelExitProcess(0);
#endif
        return 1;
    }
    gApp = app;
    gWorld = app->name.find("World") != std::string::npos;
    if (gWorld) gfx::worldMemory();
    plat::loadBindings();
    if (!gfx::init(app->w, app->h, 960, 544)) return 1;
    plat::AW = app->w; plat::AH = app->h;
    gfx::setFonts(&app->fonts);
    if (gWorld) { loadPcText(); loadPcScenes(); applyPcClock(app); applyPcAnims(app); setPcAnims(plat::optPcAnim); }
    if (const char* dc = ENVC("FNAF_DUMPCTR")) for (auto& kv : app->ois) if (kv.second->name == dc) { OIDef* d = kv.second; LOG("ctr %s type=%d dtype=%d flags=%x frames:", dc, d->type, d->dtype, d->dflags); for (int h : d->cframes) LOG(" %d", h); LOG("\n"); }
    bool headless = ENVC("FNAF_HEADLESS") != nullptr;
    if (!headless || ENVC("FNAF_AUDIO")) snd::init(); else snd::initSilent();
    const char* scr = ENVC("FNAF_SCRIPT");
    if (scr) plat::loadScript(scr);
    int startFrame = ENVC("FNAF_FRAME") ? atoi(ENVC("FNAF_FRAME")) : 0;
    Run* rh = new Run();
    rh->init(app);
    rh->startFrame(startFrame);
    pcLayout(rh);
    uint64_t last = SDL_GetTicks64();
    const double hz = (double)SDL_GetPerformanceFrequency(), kFrame = 1000.0 / 60.0;
    uint64_t lastPc = SDL_GetPerformanceCounter();
    uint64_t pf1Last = 0;
    double lag = 0, real = kFrame; bool fresh = true;   // fresh: a scene has just been loaded, the time it took does not count
    int64_t simTime = 0;
    int frameMs = 1000 / std::max(1, app->frameRate);
    int maxMs = ENVC("FNAF_RUNMS") ? atoi(ENVC("FNAF_RUNMS")) : -1;
    while (!rh->quit) {
        plat::tapAny = gWorld && rh->frameIndex == 4;
        plat::pollInput();
        if (plat::quitRequested()) break;
        int64_t dt;
        if (headless) dt = frameMs;
        else {
            if (gWorld && !fresh) {   // never faster than 60: after a slow frame the console can show the next ones back to back
                double gone = (SDL_GetPerformanceCounter() - lastPc) * 1000.0 / hz;
                if (gone < kFrame - 1.5) SDL_Delay((Uint32)(kFrame - 0.5 - gone));
            }
            uint64_t pc = SDL_GetPerformanceCounter(); real = std::min(100.0, (pc - lastPc) * 1000.0 / hz); lastPc = pc;
            if (fresh) { real = kFrame; lag = 0; fresh = false; }
            uint64_t now = SDL_GetTicks64(); dt = (int64_t)(now - last); last = now; if (dt > 100) dt = 100; if (dt < 1) dt = 1;
        }
        simTime += dt;
        bool shot = false; std::string shotName;
        if (scr) { plat::prevPad = plat::pad_; plat::scriptStep(simTime, shot, shotName); if (plat::scriptGoto >= 0) { rh->nextFrame = plat::scriptGoto; plat::scriptGoto = -1; }
            if (!plat::scriptCset.empty()) { rh->setCounters(plat::scriptCset); plat::scriptCset.clear(); } }
        if (pcs.kind) {   // a scene of the PC version plays between two frames of the game
            if (headless && !ENVC("FNAF_AUDIO")) snd::advance((int)dt);
            gfx::pump(12u << 20); gfx::streamPump(2u << 20);
            bool over = pcSceneRun(app, dt);
            if (shot && shotName != "DUMP") gfx::screenshot(shotName.c_str());
            if (maxMs >= 0 && simTime >= maxMs) break;
            if (over) { plat::blockInput(); gfx::streamClear(); LOG("-> frame %d\n", pcs.next); rh->startFrame(pcs.next); pcLayout(rh); fresh = true; }
            continue;
        }
        if (vitaMenu(rh) || pauseMenu(rh)) {   // paused: draw the frozen game and the menu, nothing steps
            plat::blockInput();
            if (rh->nextFrame < 0) {
                gfx::pump(12u << 20); gfx::streamPump(1u << 20); rh->draw(); gfx::end();
                if (shot && shotName != "DUMP") gfx::screenshot(shotName.c_str());
                if (maxMs >= 0 && simTime >= maxMs) break;
                continue;
            }
        }
        plat::cursorAllowed = !gWorld && rh->frameIndex != 3 && plat::optStick;
        if (gWorld) worldControls(rh);
        else if (bindMenu(rh)) plat::blockInput(); else { menuNav(rh); controlButtons(rh); }
        // FNaF World runs its logic once per 60 Hz frame. When the Vita cannot draw every frame, run the missed
        // logic frames without drawing them (at most 2 extra), so the game keeps its real speed instead of slow motion.
        int steps = 1;
        if (gWorld && !headless && plat::optSkip) {
            // only a frame that was really missed gets an extra step; small differences between the clock and the screen fade out
            lag += real - kFrame;
            if (fabs(real - kFrame) < 2) lag *= 0.9;
            lag = std::max(-kFrame, std::min(lag, kFrame * 3));
            static double stepMs = 0;   // how long one logic step takes lately
            if (pf1Last) stepMs += ((double)pf1Last / hz * 1000.0 - stepMs) * 0.1;
            const int most = stepMs > 7 ? 1 : stepMs > 4 ? 2 : 3;   // when the logic itself is slow, more of it would only make it worse
            while (lag >= kFrame * 0.9 && steps < most) { steps++; lag -= kFrame; }
            dt = frameMs;
        } else if (gWorld && !headless) { lag = 0; dt = frameMs; }
        extern bool gInBattle;
        if (gWorld && plat::optFast && gInBattle) steps *= 2;   // Fast battles: two logic frames per screen frame
        if (ENVC("FNAF_FORCESKIP") && gWorld) steps = atoi(ENVC("FNAF_FORCESKIP"));   // test: pretend the frame took longer
        uint64_t pf0 = SDL_GetPerformanceCounter();
        for (int st = 0; st < steps; st++) {
            if (st > 0) { plat::prevPad = plat::pad_; plat::consumeClick(); worldControls(rh); }
            rh->timerDelta = dt; rh->timer += dt; gfx::gRunTimer = (int)rh->timer;
            if (headless && !ENVC("FNAF_AUDIO")) snd::advance((int)dt);
            if (gWorld) worldFixes(rh);
            rh->step();
            if (gWorld) spaceMusic(rh);
            if (rh->nextFrame >= 0 || rh->quit) break;
        }
        uint64_t pf1 = SDL_GetPerformanceCounter();
        pf1Last = (pf1 - pf0) / std::max(1, steps);
        if (!gWorld) panelCursorAfterStep(rh);
        if (rh->nextFrame >= 0 && !rh->quit) {
            int nf = rh->nextFrame;
            if (gWorld && rh->fr && rh->fr->fadeOutMs && !ENVC("FNAF_NODRAW")) {   // the scene fades to black
                const uint64_t t0 = SDL_GetTicks64(); const int ms = rh->fr->fadeOutMs;
                for (int k = 0;; k++) {
                    const int t = headless ? k * 50 : (int)(SDL_GetTicks64() - t0); if (t >= ms) break;
                    gfx::pump(12u << 20); rh->draw(); gfx::rect(0, 0, app->w, app->h, 0, std::min(255, t * 255 / ms)); gfx::end();
                    if (!headless) SDL_Delay(1);
                }
                gfx::begin(0); gfx::end();
            }
            rh->endFrame();
            touchReset();
            if (!(app->gaNewFlags & 1)) { if (app->name.find("World") != std::string::npos) snd::stopLoops(); else snd::stopAll(); }   // FNaF 3 sets "play samples over frames": menu music keeps going
            if (nf >= (int)app->frameOffsets.size()) break;
            LOG("-> frame %d\n", nf);
            if (gWorld) gfx::streamClear();
            if (pcSceneBegin(rh, rh->frameIndex, nf, nf)) continue;
            rh->startFrame(nf);
            pcLayout(rh);
            fresh = true;
        }
        if (gWorld && rh->loopCount == 1 && preloadShown(rh)) fresh = true;
        gfx::pump(12u << 20);
        if (gWorld) { streamParty(rh); streamSelect(rh); gfx::streamPump(640u << 10); }
        uint64_t pf2 = SDL_GetPerformanceCounter();
        if (headless && ENVC("FNAF_STREAM")) SDL_Delay(ENVC("FNAF_SLOWIO") ? 13 : 8);   // test: give the background loader time, as on the console
        if (!ENVC("FNAF_NODRAW") || shot) rh->draw();   // test: logic only, except for screenshots
        { static bool perf = ENVC("FNAF_PERF") != nullptr; static double sStep = 0, sDraw = 0; static int nPerf = 0;
          if (perf) { double f = 1000.0 / SDL_GetPerformanceFrequency(); sStep += (pf1 - pf0) * f; sDraw += (SDL_GetPerformanceCounter() - pf2) * f;
            if (++nPerf == 120) { LOG("perf f%d objs=%d step %.2f ms draw %.2f ms\n", rh->frameIndex, (int)rh->objects.size(), sStep / nPerf, sDraw / nPerf); sStep = sDraw = 0; nPerf = 0; } } }
        if (shot && shotName == "DUMP") {
            for (Obj* o : rh->objects) { int a, b, c, d; rh->bbox(o, a, b, c, d); LOG("obj%s %s oi=%d t=%d pos=%d,%d box=%d,%d-%d,%d L%d vis=%d shown=%d img=%d anim=%d fr=%d blend=%d z=%d v0=%g v1=%g c=%g fl=%x\n", (o->mv && o->mv->type == 5) ? "[path]" : "", o->def->name.c_str(), o->oi, o->type, o->x, o->y, a, b, c, d, o->layer, o->visible, o->shown, o->img, o->raAnimOn, o->raAnimFrame, o->blend, o->z, o->values.size() > 0 ? o->values[0].getDouble() : 0.0, o->values.size() > 1 ? o->values[1].getDouble() : 0.0, o->cval.getDouble(), o->flags); }
            for (size_t i = 0; i < rh->gvals.size(); i++) if (rh->gvals[i].getDouble() != 0) LOG("g%d=%g ", (int)i, rh->gvals[i].getDouble());
            for (auto& kv : rh->grp) LOG("grp%d=%d ", kv.first, kv.second.active);
            LOG("\n");
            for (Obj* o : rh->objects) if (o->type == 7 && (o->def->name == "play counter" || o->def->name == "exp earned")) { for (int h : o->def->cframes) { auto* ii = gfx::info(h); if (ii) LOG("  digit %d %dx%d hot %d,%d\n", h, ii->w, ii->h, ii->hx, ii->hy); } } if (0) for (Obj* o : rh->objects) if (o->type == 7) LOG("pc dtype=%d n=%d min=%d max=%d box=%d,%d\n", o->def->dtype, (int)o->def->cframes.size(), o->cmin, o->cmax, o->boxW, o->boxH);
        }
        gfx::end();
        if (shot && shotName != "DUMP") gfx::screenshot(shotName.c_str());   // after end(): the frame may have been drawn off-screen
        if (maxMs >= 0 && simTime >= maxMs) break;
    }
    snd::shutdown();
    gfx::shutdown();
    SDL_Quit();
#ifdef __vita__
    sceKernelExitProcess(0);
#endif
    return 0;
}
