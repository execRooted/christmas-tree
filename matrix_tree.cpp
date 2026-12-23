// Build:
//   Windows (MinGW):  g++ -O2 -std=c++17 -static matrix_tree.cpp -o matrix_tree.exe
//   Windows (MSVC):   cl /O2 /EHsc /std:c++17 matrix_tree.cpp
//   Linux / macOS:    g++ -O2 -std=c++17 matrix_tree.cpp -o matrix_tree
//
// Run it in a maximized terminal window.

#define _USE_MATH_DEFINES
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#else
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

using std::max;
using std::min;
using std::string;
using std::vector;

const float PI = 3.14159265f, TAU = 2 * PI;

static uint32_t seed = 20251225u;
uint32_t nextRandom() {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed;
}
float rnd(float a = 0, float b = 1) { return a + (b - a) * (nextRandom() % 100000) / 100000.0f; }
uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float frac(float x) { return x - std::floor(x); }
float clampf(float x, float a = 0, float b = 1) { return x < a ? a : (x > b ? b : x); }

const char GLYPHS[] = "0123456789ABCDEFGHJKLMNPRSTUVXYZ<>[]{}()/\\|=+-*:;%&#$@!?^~";
const int GLYPH_COUNT = sizeof(GLYPHS) - 1;
char glyph(uint32_t x) { return GLYPHS[hash32(x) % GLYPH_COUNT]; }

struct Color {
    float r = 0, g = 0, b = 0;
    Color operator+(const Color& o) const { return {r + o.r, g + o.g, b + o.b}; }
    Color operator*(float k) const { return {r * k, g * k, b * k}; }
};
Color mix(Color a, Color b, float k) { k = clampf(k); return a * (1 - k) + b * k; }
Color hue(float h) {
    h = frac(h) * 6;
    return {clampf(std::fabs(h - 3) - 1), clampf(2 - std::fabs(h - 2)), clampf(2 - std::fabs(h - 4))};
}
const Color WHITE{1, 1, 1};

struct V3 { float x, y, z; };

volatile std::sig_atomic_t stopped = 0;
void onSignal(int) { stopped = 1; }

struct Terminal {
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD oldMode = 0;
    void start() {
        GetConsoleMode(out, &oldMode);
        SetConsoleMode(out, oldMode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        SetConsoleTitleA("Matrix Christmas Tree");
        setTimer(1);
    }
    void stop() { SetConsoleMode(out, oldMode); setTimer(0); }

    void setTimer(int start) {
        typedef UINT(WINAPI * Fn)(UINT);
        HMODULE m = LoadLibraryA("winmm.dll");
        if (!m) return;
        FARPROC p = GetProcAddress(m, start ? "timeBeginPeriod" : "timeEndPeriod");
        if (p) reinterpret_cast<Fn>(reinterpret_cast<void*>(p))(1);
    }
    void print(const string& s) {
        DWORD n; size_t i = 0;
        while (i < s.size()) {
            DWORD k = (DWORD)min<size_t>(s.size() - i, 30000);
            if (!WriteFile(out, s.data() + i, k, &n, nullptr) || n == 0) break;
            i += n;
        }
    }
    void getSize(int& w, int& h) {
        CONSOLE_SCREEN_BUFFER_INFO i;
        if (GetConsoleScreenBufferInfo(out, &i)) {
            w = i.srWindow.Right - i.srWindow.Left + 1;
            h = i.srWindow.Bottom - i.srWindow.Top + 1;
        }
    }
    int key() { return _kbhit() ? _getch() : 0; }
    void sleepFor(float s) { if (s > 0) Sleep((DWORD)(s * 1000)); }
#else
    termios old{};
    bool hasTty = false;
    void start() {
        hasTty = tcgetattr(0, &old) == 0;
        if (hasTty) {
            termios n = old;
            n.c_lflag &= ~(ICANON | ECHO);
            n.c_cc[VMIN] = 0; n.c_cc[VTIME] = 0;
            tcsetattr(0, TCSANOW, &n);
        }
    }
    void stop() { if (hasTty) tcsetattr(0, TCSANOW, &old); }
    void print(const string& s) {
        size_t i = 0;
        while (i < s.size() && !stopped) {
            ssize_t n = write(1, s.data() + i, s.size() - i);
            if (n > 0) i += n;
        }
    }
    void getSize(int& w, int& h) {
        winsize s{};
        if (ioctl(1, TIOCGWINSZ, &s) == 0 && s.ws_col > 0) { w = s.ws_col; h = s.ws_row; }
    }
    int key() { char c; return hasTty && read(0, &c, 1) == 1 ? (unsigned char)c : 0; }
    void sleepFor(float s) { if (s > 0) usleep((useconds_t)(s * 1e6f)); }
#endif
} term;

struct Cell { char c = ' '; Color col; float z = -1e9f; };
struct Shown { char c = 0; int code = -1; };

// Frame buffer with a z-buffer; only changed cells are sent to the terminal
struct Screen {
    int w = 0, h = 0;
    vector<Cell> a;
    vector<Color> glow;
    vector<Shown> old;
    string buffer;

    void resize(int W, int H) {
        w = W; h = H;
        a.assign(w * h, {}); glow.assign(w * h, {}); old.assign(w * h, {});
    }
    void clear() {
        std::fill(a.begin(), a.end(), Cell{});
        std::fill(glow.begin(), glow.end(), Color{});
    }
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    void put(int x, int y, float z, char c, Color k) {
        if (!inside(x, y)) return;
        Cell& e = a[y * w + x];
        if (z >= e.z) { e.c = c; e.col = k; e.z = z; }
    }
    void addGlow(float x, float y, float radius, Color k) {
        int rx = (int)(radius * 2) + 1, ry = (int)radius + 1, cx = (int)std::lround(x), cy = (int)std::lround(y);
        for (int j = -ry; j <= ry; j++)
            for (int i = -rx; i <= rx; i++) {
                if (!inside(cx + i, cy + j)) continue;
                float d = (i * i * .25f + j * j) / (radius * radius);
                if (d < 1) { Color& q = glow[(cy + j) * w + cx + i]; q = q + k * ((1 - d) * (1 - d)); }
            }
    }
    void text(int x, int y, const string& s, Color k, float z = 50) {
        for (size_t i = 0; i < s.size(); i++) put(x + (int)i, y, z, s[i], k);
    }

    void present() {
        buffer.clear();
        buffer += "\x1b[?2026h";
        int current = -1, px = -1, py = -1;
        char t[32];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                if (x == w - 1 && y == h - 1) continue;
                int i = y * w + x;
                Color k = a[i].col + glow[i] * (a[i].z > -5 ? .55f : .9f);
                char c = a[i].c;
                int code = 0;
                if (c != ' ') {

                    int r = (int)(clampf(k.r) * 31.99f), g = (int)(clampf(k.g) * 31.99f), b = (int)(clampf(k.b) * 31.99f);
                    code = r << 10 | g << 5 | b;
                    if (!code) c = ' ';
                }
                Shown& v = old[i];
                if (v.c == c && (v.code == code || c == ' ')) continue;
                v.c = c; v.code = code;
                if (px != x || py != y) {
                    std::snprintf(t, sizeof t, "\x1b[%d;%dH", y + 1, x + 1);
                    buffer += t;
                }
                if (c != ' ' && code != current) {
                    std::snprintf(t, sizeof t, "\x1b[38;2;%d;%d;%dm", (code >> 10) * 255 / 31, (code >> 5 & 31) * 255 / 31, (code & 31) * 255 / 31);
                    buffer += t;
                    current = code;
                }
                buffer += c;
                px = x + 1; py = y;
            }
        buffer += "\x1b[?2026l";
        term.print(buffer);
    }
} screen;

struct Theme { const char* name; Color dark, bright, head; };
const Theme THEMES[] = {
    {"GREEN", {0, .16f, .05f}, {.05f, .95f, .32f}, {.82f, 1, .88f}},
    {"ICE", {0, .1f, .2f}, {.2f, .75f, 1}, {.92f, 1, 1}},
    {"GOLD", {.18f, .1f, 0}, {1, .74f, .18f}, {1, 1, .86f}},
    {"RED", {.2f, 0, .03f}, {1, .16f, .2f}, {1, .88f, .84f}},
    {"VIOLET", {.12f, 0, .2f}, {.76f, .32f, 1}, {1, .9f, 1}},
};
const int THEME_COUNT = 5;

struct Light { Color c; float l; };
Light bulbLight(int mode, int i, float t, float a, float s) {
    const Color classic[] = {{1, .12f, .14f}, {1, .78f, .1f}, {.2f, .55f, 1}, {1, .35f, .9f}, {.2f, 1, .35f}};
    switch (mode) {
        case 0: return {hue(t * 1.2f - s * .25f), .8f + .2f * std::sin(s * 4 + i)};
        case 1: return {classic[i % 5], ((int)(s * 1.8f) + i) % 2 ? 1.f : .2f};
        case 2: return {{1, .8f, .45f}, .35f + .65f * std::pow(std::sin(s * 2 + i * 2.4f), 2.f)};
        case 3: return {hue(s * .07f), .12f + .88f * std::pow(max(0.f, std::cos((t * 1.6f - s * .6f) * TAU)), 2.f)};
        case 4: return {classic[i % 3], .12f + .88f * max(0.f, 1 - frac((i - s * 36) / 24) * 2)};
        case 5: { const Color flag[] = {{.15f, .35f, 1}, {1, .85f, .1f}, {1, .1f, .15f}};
                  return {flag[(int)(frac((a - s * .9f) / TAU) * 2.999f)], 1}; }
        case 6: return {i % 3 ? Color{.75f, .9f, 1} : Color{1, .85f, .5f}, hash32(i * 977 + (int)(s * 6 + i * .37f)) % 4 ? .12f : 1.f};
        default: return {hue(t + s * .1f), .15f + .85f * std::exp(-frac(s * 1.3f) * 3)};
    }
}
const char* LIGHT_NAMES[] = {"RAINBOW", "CLASSIC", "WARM WHITE", "WAVES", "SPIRAL", "TRICOLOR", "SPARKLE", "PULSE"};
const int LIGHT_COUNT = 8;

const char* bigLetter(char c) {
    switch (c) {
        case 'C': return " #### #     #     #      ####";
        case 'R': return "####  #   # ####  #  #  #   #";
        case 'A': return " ###  #   # ##### #   # #   #";
        case 'M': return "#   # ## ## # # # #   # #   #";
        case 'H': return "#   # #   # ##### #   # #   #";
        case 'S': return " #### #      ###      # #### ";
        case 'Y': return "#   #  # #    #     #     #  ";
        case 'I': return "#####   #     #     #   #####";
        case 'E': return "##### #     ####  #     #####";
        case 'T': return "#####   #     #     #     #  ";
        case '!': return "  #     #     #           #  ";
    }
    return "                             ";
}

struct Drop { float x, y, v; int len; uint32_t seedKey; float depth; };
struct Flake { float x, y, v, phase; char c; };
struct Particle { float x, y, vx, vy, life, total; Color c; };
struct Wave { float x, y, born; };
struct Bulb { float t, a; int i; };

struct Scene {
    int w = 0, h = 0, floorY = 0;
    float s = 0, angle = 0, speed = .75f, scale = 1, cx = 0, cy = 0;
    int mode = 0, oldMode = 0, theme = 0, rainLevel = 1;
    float modeStart = 0, glitchEnd = -1, nextGlitch = 13, nextFirework = 9, statusEnd = 0;
    bool paused = false, bigText = false;
    vector<Drop> rain;
    vector<Flake> flakes;
    vector<float> snowDepth;
    vector<Particle> particles;
    vector<Wave> waves;
    vector<Bulb> bulbs;
    vector<float> sinT, cosT;
    float camS = 0, camC = 1, rS = 0, rC = 1;
    Color dark, bright, head;

    static constexpr int NT = 300;
    static constexpr float TREE_START = 1.5f;

    void setup(int W, int H) {
        w = W; h = H;
        screen.resize(w, h);
        bigText = h >= 34 && w >= 92;
        int bottom = bigText ? 8 : 4;
        floorY = h - bottom - max(3, h / 10);
        scale = min((floorY - 1) / 2.42f, w / 4.6f);
        cx = w * .5f; cy = floorY - scale * 1.06f;
        rain.clear(); flakes.clear(); particles.clear();
        snowDepth.assign(w, 0);
        refillRain();
        int nf = w * h / 130;
        for (int i = 0; i < nf; i++) flakes.push_back({rnd(0, (float)w), rnd(0, (float)h), rnd(3, 9), rnd(0, TAU), "..'*+o"[nextRandom() % 6]});
        sinT.resize(NT); cosT.resize(NT);
        for (int i = 0; i < NT; i++) { sinT[i] = std::sin(i * TAU / NT); cosT[i] = std::cos(i * TAU / NT); }
        bulbs.clear();
        int nb = (int)clampf(scale * 10, 80, 260);
        for (int i = 0; i < nb; i++) { float t = .07f + .9f * std::sqrt((i + .5f) / nb); bulbs.push_back({t, t * 6.4f * TAU, i}); }
    }
    void refillRain() {
        size_t n = (size_t)(w * (rainLevel == 0 ? .45f : rainLevel == 1 ? 1.1f : 2.0f));
        while (rain.size() > n) rain.pop_back();
        while (rain.size() < n) { Drop p; resetDrop(p, true); rain.push_back(p); }
    }
    void resetDrop(Drop& p, bool anywhere) {
        p.depth = rnd(.25f, 1);
        p.x = (float)(nextRandom() % max(1, w));
        p.len = (int)rnd(6, 10 + h * .55f);
        p.y = anywhere ? rnd(-h * 1.2f, (float)h) : rnd(-h * .5f, 0);
        p.v = rnd(9, 20) * (.5f + .7f * p.depth);
        p.seedKey = nextRandom();
    }

    // 3D point -> screen position; terminal cells are twice as tall as wide
    bool project(V3 p, bool rotate, float& x, float& y, float& z) const {
        if (rotate) p = {p.x * rC + p.z * rS, p.y, -p.x * rS + p.z * rC};
        float Y = p.y * camC - p.z * camS;
        z = p.y * camS + p.z * camC;
        float k = 5.2f / (5.2f - z);
        x = cx + p.x * scale * 2 * k;
        y = cy - Y * scale * k;
        return true;
    }
    void plot(V3 p, char c, Color k, float dz = 0, bool rotate = true) {
        float x, y, z;
        project(p, rotate, x, y, z);
        screen.put((int)std::lround(x), (int)std::lround(y), z + dz, c, k);
    }

    // 0..1: how far the tree has materialized at this height (bottom to top)
    float presence(float y) const { return clampf((s - TREE_START - (y + 1) * 1.7f) / 1.2f); }

    void drawRain(float dt) {
        for (auto& p : rain) {
            p.y += p.v * dt;
            if (p.y - p.len > h) resetDrop(p, false);
            int headY = (int)std::floor(p.y), x = (int)p.x;
            for (int k = 0; k < p.len; k++) {
                int y = headY - k;
                if (y < 0 || y >= h) continue;
                float f = 1 - (float)k / p.len;
                uint32_t q = p.seedKey + y * 131;

                char c = glyph(q + (uint32_t)(s * (hash32(q) % 5 ? .7f : 9.f)) * 7919u);
                Color u = k == 0 ? head : k < 3 ? mix(bright, head, .45f) : mix(dark, bright, f * f);
                screen.put(x, y, -20 + p.depth, c, u * (.25f + .6f * p.depth));
            }
        }
    }

    void drawFloor() {
        for (int y = floorY; y < h; y++) {
            float d = (y - floorY + .6f) / (float)(h - floorY);
            float dist = 1 / (d + .12f);
            bool horiz = frac(dist * 1.15f + s * .25f) < .13f + .06f * dist * .3f;
            for (int x = 0; x < w; x++) {
                float u = (x - cx) * dist / w * 7.5f;
                float g = std::fabs(frac(u) - .5f);
                bool vert = g > .5f - .055f * dist * (90.f / w);
                float l = .18f + .5f * d;
                if (vert || horiz) screen.put(x, y, -10, horiz && vert ? '+' : horiz ? '-' : (x < cx ? '/' : '\\'), bright * l * .75f);
                else screen.put(x, y, -11, ' ', {});
            }
        }
    }

    void drawTree() {
        const int TIERS = 6;
        const float TREE_R = .84f;

        for (int i = 0; i < 40; i++)
            for (int j = 0; j < 10; j++) {
                float a = i * TAU / 40, y = -1.08f + j * .04f;
                if (rnd() < presence(-1)) plot({std::cos(a) * .1f, y, std::sin(a) * .1f}, "|!H"[(i + j) % 3], Color{.5f, .3f, .14f} * (.6f + .4f * std::sin(a + angle)));
            }

        for (int e = 0; e < TIERS; e++) {
            float t0 = (float)e / TIERS, t1 = (e + 1.f) / TIERS;
            float y0 = 1 - 1.76f * max(0.f, t0 - .05f), y1 = 1 - 1.76f * t1;
            float r0 = TREE_R * (t0 * .5f + .01f), r1 = TREE_R * (t1 * .95f + .05f);
            int steps = max(5, (int)(scale * .42f));
            for (int i = 0; i < NT; i++) {
                float jag = 1 + .13f * std::sin(i * TAU / NT * (7 + 2 * e) + e) + .06f * (hash32(i * 31 + e) % 100 / 100.f - .5f);
                for (int j = 0; j <= steps; j++) {
                    float v = (float)j / steps, r = (r0 + (r1 - r0) * std::pow(v, .85f)) * (1 + (jag - 1) * v);
                    float y = y0 + (y1 - y0) * v - .09f * v * v * (jag - .85f) * 2;
                    float done = presence(y);
                    uint32_t q = i * 7919u + e * 104729u + j * 31u;
                    if (done <= hash32(q) % 1000 / 1000.f) continue;

                    float nx = cosT[i] * rC + sinT[i] * rS, nz = -cosT[i] * rS + sinT[i] * rC;
                    if (nz < -.45f) continue;
                    float l = clampf(.36f + .5f * nz - .3f * nx) * (.12f + 1.05f * std::pow(v, 1.4f));

                    uint32_t col = hash32(i / 3 + e * 1000);
                    float flow = frac((t0 + v / TIERS) * 1.6f - s * (.22f + col % 100 * .003f) + col % 997 / 997.f);
                    float tip = std::pow(flow, 7.f);
                    Color base = mix(dark * .8f, bright, clampf(l * .75f + .4f * flow * l));
                    Color k = mix(base, head, tip * .85f * (.3f + l));
                    if (v > .86f && hash32(q + 5) % 100 < 22) k = mix(k, WHITE, .6f * l + .15f);
                    if (done < 1) k = mix(k, head, 1 - done);
                    plot({cosT[i] * r, y, sinT[i] * r}, glyph(q + (uint32_t)(s * (1.5f + col % 7))), k);
                }
            }
        }

        const Color cg[] = {{1, .16f, .2f}, {1, .8f, .2f}, {.3f, .6f, 1}, {.85f, .35f, 1}, {1, .5f, .15f}};
        for (int g = 0; g < 17; g++) {
            float t = .2f + .76f * std::sqrt((g + .5f) / 17), a = g * 2.39996f;
            float r = TREE_R * t * 1.0f, y = 1 - 1.76f * t - .02f, R = .045f + .03f * t;
            if (presence(y) < 1) continue;
            float X = std::cos(a) * r, Z = std::sin(a) * r;
            float x2 = X * rC + Z * rS, z2 = -X * rS + Z * rC;
            y += .012f * std::sin(s * 2 + g);
            for (int i = 0; i < 9; i++)
                for (int j = 0; j < 16; j++) {
                    float p = (i / 8.f - .5f) * PI, q = j * TAU / 16;
                    V3 n{std::cos(p) * std::cos(q), std::sin(p), std::cos(p) * std::sin(q)};
                    if (n.z < 0) continue;
                    float l = clampf(-.45f * n.x + .5f * n.y + .65f * n.z);
                    plot({x2 + n.x * R, y + n.y * R, z2 + n.z * R}, ".:oO0@"[(int)(l * 5.99f)], mix(cg[g % 5] * (.35f + .75f * l), WHITE, std::pow(l, 14.f)), .08f, false);
                }
        }

        float blend = clampf((s - modeStart) / 1.5f);
        for (auto& b : bulbs) {
            float r = TREE_R * b.t * .99f + .035f, y = 1 - 1.76f * b.t;
            if (presence(y) < 1) continue;
            Light q = bulbLight(blend >= b.t ? mode : oldMode, b.i, b.t, b.a + angle, s);
            float x, yy, z;
            project({std::cos(b.a) * r, y, std::sin(b.a) * r}, true, x, yy, z);
            if (z < -.02f) continue;
            int ix = (int)std::lround(x), iy = (int)std::lround(yy);
            screen.put(ix, iy, z + .16f, q.l > .7f ? '@' : q.l > .35f ? 'o' : '.', mix(q.c * (.35f + .65f * q.l), WHITE, q.l > .85f ? .45f : 0));
            if (q.l > .25f) screen.addGlow(x, yy, max(1.6f, scale * .085f), q.c * (q.l * .62f));
        }
        drawGifts();
        drawStar();
    }

    void drawGifts() {
        const Color cc[] = {{.95f, .15f, .22f}, {.2f, .5f, 1}, {.25f, .85f, .4f}, {.75f, .3f, .95f}, {1, .6f, .15f}};
        for (int g = 0; g < 5; g++) {
            float a = g * TAU / 5 + .3f, R = .62f, m = .1f + .025f * (g % 3), H = m * (1.1f + .3f * (g % 2));
            if (s < TREE_START + 4.2f + g * .25f) continue;
            float hop = std::fabs(std::sin(s * 2.4f + g * 1.3f)) * .05f * (frac(s * .13f + g * .2f) < .25f);
            V3 c{std::cos(a) * R, -1.06f + H + hop, std::sin(a) * R};
            int n = max(6, (int)(scale * m * 3.4f));
            for (int f = 0; f < 5; f++)
                for (int i = 0; i <= n; i++)
                    for (int j = 0; j <= n; j++) {
                        float u = 2.f * i / n - 1, v = 2.f * j / n - 1;
                        V3 p = f == 0 ? V3{u * m, v * H, m} : f == 1 ? V3{u * m, v * H, -m} : f == 2 ? V3{m, v * H, u * m} : f == 3 ? V3{-m, v * H, u * m} : V3{u * m, H, v * m};
                        bool ribbon = std::fabs(u) < .2f || (f < 4 ? std::fabs(v) < .16f : std::fabs(v) < .2f);
                        float l = f == 4 ? 1.f : .6f + .12f * (f % 4);
                        plot({c.x + p.x, c.y + p.y, c.z + p.z}, ribbon ? '#' : f == 4 ? '=' : glyph(g * 91 + f * 7 + i * 3 + j * 17), (ribbon ? Color{1, .9f, .5f} : cc[g]) * l, .02f);
                    }
        }
    }

    void drawStar() {
        if (s < TREE_START + 4.1f) return;
        float grow = clampf((s - TREE_START - 4.1f) / .8f), getSize = .19f * grow * (1 + .08f * std::sin(s * 5));
        const float Y = 1.1f;
        float a0 = -angle * 2.2f;
        for (int i = 0; i < 160; i++) {
            float a = i * TAU / 160, u = frac(a / TAU * 5);
            float m = getSize * (.42f + .58f * std::pow(std::fabs(2 * u - 1), 1.3f));
            for (int j = 0; j < 9; j++) {
                float q = j / 8.f, X = std::sin(a) * m * q, L = std::cos(a) * m * q, thick = .035f * (1 - q);
                for (int f = -1; f <= 1; f += 2)
                    plot({X * std::cos(a0) + f * thick * std::sin(a0), Y + L, X * std::sin(a0) - f * thick * std::cos(a0)}, "*+x%#"[(i + j) % 5], mix({1, .72f, .12f}, WHITE, .3f + .5f * (1 - q)), .4f);
            }
        }
        float x, y, z;
        project({0, Y, 0}, false, x, y, z);
        screen.addGlow(x, y, scale * .34f * grow, Color{1, .75f, .25f} * (.5f + .12f * std::sin(s * 6)));
        for (int r = 0; r < 8; r++) {
            float a = r * TAU / 8 + s * .5f, len = scale * (r % 2 ? .3f : .44f) * (.8f + .2f * std::sin(s * 3 + r));
            for (float d = scale * .17f; d < len; d += .5f)
                screen.put((int)std::lround(x + std::cos(a) * d * 2), (int)std::lround(y + std::sin(a) * d), -1.5f, std::fabs(std::sin(a)) < .38f ? '-' : std::fabs(std::cos(a)) < .38f ? '|' : (std::sin(a) * std::cos(a) > 0 ? '\\' : '/'), Color{1, .85f, .4f} * (1 - d / len));
        }
    }

    void drawSnow(float dt) {
        float wind = 5 * std::sin(s * .33f) + 2.5f * std::sin(s * .9f);
        for (auto& f : flakes) {
            f.x += (wind * f.v / 7 + 2 * std::sin(s * 1.6f + f.phase)) * dt;
            f.y += f.v * dt;
            if (f.x < 0) f.x += w;
            if (f.x >= w) f.x -= w;
            int x = min(w - 1, max(0, (int)f.x));
            if (f.y >= floorY + 1 - snowDepth[x] && f.v < 6) {
                if (snowDepth[x] < 2.2f) snowDepth[x] += .1f;
                f.y = rnd(-6, 0); f.x = rnd(0, (float)w);
            } else if (f.y >= h) { f.y = rnd(-4, 0); f.x = rnd(0, (float)w); }
            screen.put(x, (int)f.y, f.v > 7 ? 5.f : -3.f, f.c, Color{.8f, .92f, 1} * (.4f + f.v * .07f));
        }
        for (int x = 0; x < w; x++) {
            float m = snowDepth[x];
            if (x > 0 && x < w - 1) snowDepth[x] = m * .98f + (snowDepth[x - 1] + snowDepth[x + 1]) * .01f;
            for (int k = 0; k < 3; k++) {
                float q = clampf(m - k);
                if (q > .08f) screen.put(x, floorY - k, -2.5f, ".:*#%"[min(4, (int)(q * 5))], Color{.62f, .8f, .86f} * (.45f + .4f * q));
            }
        }
    }

    void firework(float x, float y) {
        Color c1 = hue(rnd()), c2 = hue(rnd());
        int kind = nextRandom() % 2, n = 110;
        float V = h * .5f;
        for (int i = 0; i < n; i++) {
            float a = i * TAU / n, vx, vy;
            if (kind == 0) { float v = V * std::sqrt(rnd()); vx = std::cos(a) * v; vy = std::sin(a) * v; }
            else { vx = std::cos(a) * V * .9f; vy = std::sin(a) * V * .9f; }
            float t = rnd(.9f, 1.8f);
            particles.push_back({x, y, vx * 2, vy, t, t, i % 2 ? c1 : c2});
        }
        waves.push_back({x, y, s});
    }
    void drawParticles(float dt) {
        for (auto& p : particles) {
            p.life -= dt;
            p.vx *= 1 - 1.7f * dt; p.vy = p.vy * (1 - 1.7f * dt) + 7 * dt;
            p.x += p.vx * dt; p.y += p.vy * dt;
            float k = p.life / p.total;
            if (k > 0) screen.put((int)p.x, (int)p.y, 6, k > .7f ? '@' : k > .45f ? '*' : k > .22f ? '+' : '.', mix(p.c, WHITE, k * 1.6f - 1) * (.25f + .85f * k));
        }
        particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle& p) { return p.life <= 0; }), particles.end());
    }

    void drawText() {
        float textStart = TREE_START + 5;
        if (s < textStart) return;
        const string t = "MERRY CHRISTMAS!";
        if (bigText) {
            int width = 0;
            for (char c : t) width += c == ' ' ? 4 : 6;
            int x0 = (w - width + 1) / 2, y0 = h - 7;
            for (int y = y0 - 1; y < y0 + 6; y++)
                for (int x = x0 - 3; x < x0 + width + 2; x++) screen.put(x, y, 38, ' ', {});
            for (size_t i = 0; i < t.size(); i++) {
                const char* p = bigLetter(t[i]);
                float done = clampf((s - textStart - i * .13f) / 1.1f);
                int hopY = std::sin(s * 2.f - i * .4f) > .93f ? -1 : 0;
                for (int y = 0; y < 5 && t[i] != ' '; y++)
                    for (int x = 0; x < 5; x++) {
                        uint32_t q = (uint32_t)(i * 97 + y * 13 + x * 7);
                        bool solid = p[y * 6 + x] == '#';
                        bool noise = done < 1 && done > 0 && hash32(q + (int)(s * 20)) % 100 < 100 * (1 - done);
                        if (!noise && !(solid && done > .3f)) { if (done > 0) screen.put(x0 + x, y0 + y + hopY, 39, ' ', {}); continue; }
                        float shine = .5f + .5f * std::sin(s * 3 - (x0 + x) * .16f + y * .4f);
                        Color k = noise ? bright * .8f : mix(mix(bright, head, .35f + .35f * shine), WHITE, std::pow(shine, 6.f) * .9f);
                        screen.put(x0 + x, y0 + y + hopY, 40, noise || hash32(q + (int)(s * 3)) % 40 == 0 ? glyph(q + (int)(s * 15)) : '#', k);
                    }
                x0 += t[i] == ' ' ? 4 : 6;
            }
        } else {
            string r = "* * *  MERRY CHRISTMAS!  * * *";
            for (size_t i = 0; i < r.size(); i++) screen.put((w - (int)r.size()) / 2 + (int)i, h - 3, 40, r[i], mix({1, .8f, .3f}, WHITE, .5f + .5f * std::sin(s * 4 - i * .5f)));
        }
    }

    void drawHud() {
        std::time_t t = std::time(nullptr);
        std::tm a = *std::localtime(&t);
        char z[96];
        if (a.tm_mon == 11 && a.tm_mday >= 25 && a.tm_mday <= 27) std::snprintf(z, sizeof z, "IT'S CHRISTMAS! HAPPY HOLIDAYS!");
        else {
            std::tm c{}; c.tm_year = a.tm_year + (a.tm_mon == 11 && a.tm_mday > 27); c.tm_mon = 11; c.tm_mday = 25; c.tm_isdst = -1;
            long d = (long)std::difftime(std::mktime(&c), t);
            std::snprintf(z, sizeof z, "CHRISTMAS IN: %ldd %02ld:%02ld:%02ld", d / 86400, d / 3600 % 24, d / 60 % 60, d % 60);
        }
        screen.text(2, 1, z, head);
        if (s < statusEnd) screen.text(2, 2, string("LIGHTS: ") + LIGHT_NAMES[mode] + "   COLOR: " + THEMES[theme].name, bright);
        string j = "SPACE lights  C color  F fireworks  W wave  G glitch  R rain  V speed  P pause  Q quit";
        if ((int)j.size() > w - 2) j = "SPACE C F W G R V P  Q=quit";
        screen.text((w - (int)j.size()) / 2, h - 1, j, mix(dark, bright, .55f));
    }

    void postProcess() {
        auto& a = screen.a;
        for (auto& u : waves) {
            float r = (s - u.born) * h * .95f, power = clampf(1.3f - (s - u.born));
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    float d = std::hypot((x - u.x) * .5f, y - u.y) - r;
                    if (d > -5 && d < 0) {
                        Cell& c = a[y * w + x];
                        float k = (1 + d / 5) * power;
                        if (c.c == ' ' && k > .35f) c.c = glyph(x * 31 + y * 17 + (int)(s * 30));
                        c.col = c.col * (1 + k) + mix(bright, head, k) * k * .7f;
                    }
                }
        }
        waves.erase(std::remove_if(waves.begin(), waves.end(), [this](const Wave& u) { return s - u.born > 1.4f; }), waves.end());
        if (s > nextGlitch) { glitchEnd = s + rnd(.18f, .4f); nextGlitch = s + rnd(10, 20); }
        if (s < glitchEnd) {
            vector<Cell> row(w);
            for (int y = 0; y < h; y++) {
                uint32_t q = hash32(y / 2 * 71 + (int)(s * 16) * 1013);
                if (q % 100 > 38) continue;
                int d = (int)(q >> 8) % 13 - 6;
                for (int x = 0; x < w; x++) row[x] = a[y * w + ((x + d) % w + w) % w];
                for (int x = 0; x < w; x++) {
                    Cell c = row[x];
                    const Cell& st = row[max(0, x - 2)];
                    c.col = {max(c.col.r, st.col.r * .9f), c.col.g, max(c.col.b, row[min(w - 1, x + 2)].col.b)};
                    if (q % 5 == 0 && c.c != ' ') c.c = glyph(x + y * 7 + (int)(s * 40));
                    a[y * w + x] = c;
                }
            }
        }
    }

    void nextLights() { oldMode = mode; mode = (mode + 1) % LIGHT_COUNT; modeStart = s; statusEnd = s + 4; }
    bool key(int k) {
        switch (k) {
            case ' ': nextLights(); break;
            case 'c': case 'C': theme = (theme + 1) % THEME_COUNT; statusEnd = s + 4; break;
            case 'f': case 'F': for (int i = 0; i < 3; i++) firework(rnd(w * .1f, w * .9f), rnd(h * .1f, h * .4f)); break;
            case 'w': case 'W': waves.push_back({cx, cy, s}); break;
            case 'g': case 'G': glitchEnd = s + .7f; break;
            case 'r': case 'R': rainLevel = (rainLevel + 1) % 3; refillRain(); break;
            case 'v': case 'V': speed = speed > 1.4f ? .35f : speed + .4f; break;
            case 'p': case 'P': paused = !paused; break;
            case 'q': case 'Q': case 27: return false;
        }
        return true;
    }

    void frame(float dt) {
        s += dt;
        angle = std::fmod(angle + speed * dt, TAU * 100);
        rS = std::sin(-angle); rC = std::cos(-angle);
        float tilt = .2f + .1f * std::sin(s * .3f);
        camS = std::sin(tilt); camC = std::cos(tilt);
        float k = clampf(dt * 3);
        dark = mix(dark, THEMES[theme].dark, k); bright = mix(bright, THEMES[theme].bright, k); head = mix(head, THEMES[theme].head, k);
        if (s - modeStart > 9 && s > TREE_START + 6) nextLights();
        if (s > TREE_START + 5 && s > nextFirework) { firework(rnd() < .5f ? rnd(w * .08f, w * .28f) : rnd(w * .72f, w * .92f), rnd(h * .12f, h * .35f)); nextFirework = s + rnd(3, 7); }

        screen.clear();
        drawRain(dt);
        if (s > TREE_START - .3f) { drawFloor(); drawTree(); drawSnow(dt); }
        drawParticles(dt);
        drawText();
        drawHud();
        postProcess();
        screen.present();
    }
} scene;

int main() {
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    seed ^= (uint32_t)std::time(nullptr) * 2654435761u;
    if (!seed) seed = 1;

    term.start();
    term.print("\x1b[?1049h\x1b[?25l\x1b[0m\x1b[40m\x1b[2J");
    int w = 100, h = 40;
    term.getSize(w, h);
    w = min(w, 260); h = min(h, 90);
    scene.dark = THEMES[0].dark; scene.bright = THEMES[0].bright; scene.head = THEMES[0].head;
    scene.setup(max(w, 20), max(h, 12));

    using Clock = std::chrono::steady_clock;
    auto prev = Clock::now();
    while (!stopped) {
        auto now = Clock::now();
        float dt = min(std::chrono::duration<float>(now - prev).count(), .1f);
        prev = now;

        bool done = false;
        for (int k; (k = term.key()) != 0;) if (!scene.key(k)) done = true;
        if (done) break;

        int W = w, H = h;
        term.getSize(W, H);
        W = min(W, 260); H = min(H, 90);
        if (W != w || H != h) {
            w = W; h = H;
            term.print("\x1b[2J");
            scene.setup(max(w, 20), max(h, 12));
        }
        if (!scene.paused) scene.frame(dt);
        term.sleepFor(1 / 30.f - std::chrono::duration<float>(Clock::now() - now).count());
    }
    stopped = 0;
    term.print("\x1b[0m\x1b[2J\x1b[?25h\x1b[?1049l");
    term.stop();
    std::puts("Merry Christmas!");
    return 0;
}

