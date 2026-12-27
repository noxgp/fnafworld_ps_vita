// FNaF3 Vita port - platform layer (SDL2 on Vita and on desktop)
#pragma once
#include "common.hpp"

struct ImgInfo { uint32_t off = 0, sz = 0; int tf = 0, tw = 0, th = 0, w = 0, h = 0, hx = 0, hy = 0, ax = 0, ay = 0; };

namespace gfx {
bool init(int appW, int appH, int screenW, int screenH);
void shutdown();
void worldMemory();
const ImgInfo* info(int handle);
void warp(int effect, int dir, float zoom, int waves, int pdir);   // 0 panorama, 1 perspective, 2 sine waves
void imageSnap(int handle, float x, float y, int opacity, bool additive);   // scenery: edges on whole screen pixels
enum { FX_INVERT = 1 << 18, FX_MONO = 1 << 19 };   // added to a picture's handle: its negative / grey copy
int makeImage(int w, int h, const uint8_t* rgba);   // a picture made by the port, drawn like any other
void begin(int bgColor);
void end();
// draw image with hotspot at (x,y) frame coordinates
void image(int handle, float x, float y, float sx, float sy, float angle, int opacity, uint32_t rgb, bool additive);
void clip(int x, int y, int w, int h);
void noclip();
void rect(int x, int y, int w, int h, uint32_t rgb, int opacity);
void text(int font, const std::string& s, int x, int y, int w, int h, uint32_t rgb, int flags, int opacity);
void measure(int font, const std::string& s, int& w, int& h);
void setFonts(const std::map<int, struct FontDef>* fonts);
bool alphaAt(int handle, int px, int py);   // pixel opacity test (local image coords)
const uint8_t* maskOf(int handle);           // tw x th opacity table; null = opaque everywhere. Valid until the next mask is made
void screenshot(const char* path);
void setPerspective(bool on, float amount);
void setLetterbox(bool on);                                  // Display Mode: 4:3 with borders instead of stretched
void viewSize(int& w, int& h);   // the picture on screen in pixels (725x544 in 4:3 mode)
void touchToGame(float nx, float ny, float& x, float& y);    // normalized touch -> frame coords
void screenToGame(float px, float py, float& x, float& y);   // window pixels -> frame coords
void flushCache();
void preload(const std::vector<int>& imgs);
void prefetchAsync(const std::vector<int>& imgs);
void pump(size_t maxBytes);
bool streaming();                                 // FNaF World: pictures are read in the background
bool ready(int img);                              // already in video memory
void want(const int* imgs, int n, bool urgent);   // read these in the background
bool streamIdle(); void streamPump(size_t maxBytes); void streamClear();
}

namespace snd {
bool init();
void shutdown();
int swapSound(int android, int pc);   // number for "the PC sound if PC MUSIC is on and its file is there, else the Android one (-1: none)"
void play(int sound, int channel, int loops, int volume, int prio = -1);   // channel -1 = any, loops 0 = infinite
void stopSound(int sound);
void stopChannel(int ch);
void stopAll();
void stopLoops();
void setChannelVolume(int ch, int vol);
void setMainVolume(int vol);
bool channelPlaying(int ch);
bool channelPaused(int ch);
void pauseChannel(int ch, bool p);
void pauseAll(bool p);
int  channelPos(int ch);
int  channelSound(int ch);
bool soundPlaying(int sound);
bool havePcMusic();       // full-length tracks of the PC version are in the data
void switchPcMusic();     // after PC OPTIONS > PC MUSIC changed
}

namespace plat {
extern int optCamMap, optStick, optMenuSnd, optCredit, optLoadIcon, optCRT, optPcAnim, optAuto, optSkip, optFast, optHpBar, optHideStick, optFps, optPcFx, optPcIntro, optPcEnd, optPcText, optPcMus, optPcPlat;
extern bool crouch, spaceManual, fireHeld;   // Freddy in Space: Down is held / the player fires with Square, no automatic fire   // Extra Options
struct Touch { int id; float x, y; bool down; };
void pollInput();
bool quitRequested();
int mouseX();        // frame coordinates
int mouseY();
bool mouseDown();
bool mouseClicked();  // went down this poll
void consumeClick();
bool keyDown(int vk);
bool keyPressed(int vk);
const std::vector<Touch>& touches();
std::vector<int>& newTouches();
std::vector<int>& endedTouches();
extern std::map<int, std::pair<float, float>> lastPos;
void vibrate(int ms);
}

namespace plat { extern int gPadArrows; }
