// cat_clock_y4m.cpp
// Generates a colored YUV4MPEG2 (C444) video of a pixel-art cat clock.
// Hands start at the current local time. Tail swings like a pendulum.
//
// Build: clang++ -std=c++17 -O2 cat_clock_y4m.cpp -o cat_clock_y4m
// Run:   ./cat_clock_y4m [W H FPS SECONDS] [--swapuv]

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

using std::uint8_t;

// ------------------------------ Y4M writer ------------------------------
struct Y4M {
    std::ofstream f;
    int W, H, FPS;
    bool swapUV;
    Y4M(const std::string& path, int w, int h, int fps, bool swapuv)
        : W(w), H(h), FPS(fps), swapUV(swapuv) {
        f.open(path, std::ios::binary);
        if (!f) throw std::runtime_error("Failed to open " + path);
        f << "YUV4MPEG2 W" << W << " H" << H << " F" << FPS << ":1 Ip A1:1 C444\n";
    }
    void frame(const std::vector<uint8_t>& Y,
               const std::vector<uint8_t>& Cb,
               const std::vector<uint8_t>& Cr) {
        f << "FRAME\n";
        f.write(reinterpret_cast<const char*>(Y.data()),  Y.size());
        if (swapUV) {
            f.write(reinterpret_cast<const char*>(Cr.data()), Cr.size());
            f.write(reinterpret_cast<const char*>(Cb.data()), Cb.size());
        } else {
            f.write(reinterpret_cast<const char*>(Cb.data()), Cb.size());
            f.write(reinterpret_cast<const char*>(Cr.data()), Cr.size());
        }
    }
};

// ------------------------------ Color helpers ------------------------------
static inline float clamp01(float v){ return std::max(0.0f, std::min(1.0f, v)); }

static inline void rgb_to_ycbcr601(uint8_t r, uint8_t g, uint8_t b,
                                   uint8_t& Y, uint8_t& Cb, uint8_t& Cr) {
    float rf=r, gf=g, bf=b;
    float y  = 16.0f  + (  65.738f*rf + 129.057f*gf +  25.064f*bf)/256.0f;
    float cb = 128.0f + (- 37.945f*rf -  74.494f*gf + 112.439f*bf)/256.0f;
    float cr = 128.0f + ( 112.439f*rf -  94.154f*gf -  18.285f*bf)/256.0f;
    auto clipY  = [](float v){ return (uint8_t)std::lround(std::max(16.0f,  std::min(235.0f, v))); };
    auto clipC  = [](float v){ return (uint8_t)std::lround(std::max(16.0f,  std::min(240.0f, v))); };
    Y  = clipY(y); Cb = clipC(cb); Cr = clipC(cr);
}

struct Pix { uint8_t Y, Cb, Cr; };

static inline Pix RGB(uint8_t r, uint8_t g, uint8_t b){
    Pix p; rgb_to_ycbcr601(r,g,b, p.Y,p.Cb,p.Cr); return p;
}

static const Pix COL_BLACK = RGB(0,0,0);
static const Pix COL_WHITE = RGB(255,255,255);
static const Pix COL_GRAY(int v){ return RGB(v,v,v); }
static const Pix COL_RED   = RGB(220, 40, 40);

// ------------------------------ 2D drawing ------------------------------
struct FB {
    int W, H;
    std::vector<uint8_t> Y, Cb, Cr;
    FB(int w, int h): W(w), H(h), Y(w*h), Cb(w*h), Cr(w*h) {}
    inline bool inside(int x,int y) const { return (unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H; }
    inline void px(int x,int y,const Pix& c){
        if (!inside(x,y)) return; int i = y*W + x;
        Y[i]=c.Y; Cb[i]=c.Cb; Cr[i]=c.Cr;
    }
    void fill(const Pix& c){
        std::fill(Y.begin(), Y.end(), c.Y);
        std::fill(Cb.begin(), Cb.end(), c.Cb);
        std::fill(Cr.begin(), Cr.end(), c.Cr);
    }
    void vgrad(const Pix& top, const Pix& bot){
        for (int y=0;y<H;++y){
            float t=float(y)/float(H-1);
            uint8_t Yv = (uint8_t)std::lround((1-t)*top.Y + t*bot.Y);
            uint8_t Uv = (uint8_t)std::lround((1-t)*top.Cb + t*bot.Cb);
            uint8_t Vv = (uint8_t)std::lround((1-t)*top.Cr + t*bot.Cr);
            int row=y*W;
            for (int x=0;x<W;++x){ Y[row+x]=Yv; Cb[row+x]=Uv; Cr[row+x]=Vv; }
        }
    }
};

static inline void circle_fill(FB& fb, int cx,int cy,int r, const Pix& c){
    int x0=std::max(0, cx-r), x1=std::min(fb.W-1, cx+r);
    int y0=std::max(0, cy-r), y1=std::min(fb.H-1, cy+r);
    int r2=r*r;
    for(int y=y0;y<=y1;++y){ int dy=y-cy; int dy2=dy*dy;
        int row=y*fb.W;
        for(int x=x0;x<=x1;++x){ int dx=x-cx; if(dx*dx+dy2>r2) continue;
            int i=row+x; fb.Y[i]=c.Y; fb.Cb[i]=c.Cb; fb.Cr[i]=c.Cr;
        }
    }
}

static inline void ring(FB& fb, int cx,int cy,int rOuter,int rInner, const Pix& c){
    int x0=std::max(0, cx-rOuter), x1=std::min(fb.W-1, cx+rOuter);
    int y0=std::max(0, cy-rOuter), y1=std::min(fb.H-1, cy+rOuter);
    int ro2=rOuter*rOuter, ri2=rInner*rInner;
    for(int y=y0;y<=y1;++y){ int dy=y-cy; int dy2=dy*dy;
        int row=y*fb.W;
        for(int x=x0;x<=x1;++x){ int dx=x-cx; int d2=dx*dx+dy2; if(d2>ro2||d2<ri2) continue;
            int i=row+x; fb.Y[i]=c.Y; fb.Cb[i]=c.Cb; fb.Cr[i]=c.Cr;
        }
    }
}

static inline void line_thick(FB& fb, float x0,float y0,float x1,float y1, float thickness, const Pix& c){
    // simple capsule raster (sample along segment; stamp discs)
    int steps = (int)std::max(std::abs(x1-x0), std::abs(y1-y0));
    steps = std::max(steps, 1);
    float r = thickness * 0.5f;
    for(int i=0;i<=steps;++i){
        float t = float(i)/float(steps);
        int x = (int)std::lround(x0 + (x1-x0)*t);
        int y = (int)std::lround(y0 + (y1-y0)*t);
        circle_fill(fb, x,y, (int)std::ceil(r), c);
    }
}

static inline void tri_fill(FB& fb, float x0,float y0,float x1,float y1,float x2,float y2, const Pix& c){
    // barycentric fill
    int minx = (int)std::floor(std::min({x0,x1,x2}));
    int maxx = (int)std::ceil (std::max({x0,x1,x2}));
    int miny = (int)std::floor(std::min({y0,y1,y2}));
    int maxy = (int)std::ceil (std::max({y0,y1,y2}));
    float denom = (y1 - y2)*(x0 - x2) + (x2 - x1)*(y0 - y2);
    if (std::fabs(denom) < 1e-6f) return;
    for(int y=miny; y<=maxy; ++y){
        for(int x=minx; x<=maxx; ++x){
            float a = ((y1 - y2)*(x - x2) + (x2 - x1)*(y - y2)) / denom;
            float b = ((y2 - y0)*(x - x2) + (x0 - x2)*(y - y2)) / denom;
            float g = 1.0f - a - b;
            if (a>=0 && b>=0 && g>=0) fb.px(x,y,c);
        }
    }
}

// 3x5 tiny font for digits 0-9 (monospace), rendered with scale s
static const uint8_t DIGITS[10][5] = {
    {0b111,0b101,0b101,0b101,0b111}, // 0
    {0b010,0b110,0b010,0b010,0b111}, // 1
    {0b111,0b001,0b111,0b100,0b111}, // 2
    {0b111,0b001,0b111,0b001,0b111}, // 3
    {0b101,0b101,0b111,0b001,0b001}, // 4
    {0b111,0b100,0b111,0b001,0b111}, // 5
    {0b111,0b100,0b111,0b101,0b111}, // 6
    {0b111,0b001,0b010,0b010,0b010}, // 7
    {0b111,0b101,0b111,0b101,0b111}, // 8
    {0b111,0b101,0b111,0b001,0b111}, // 9
};
static void draw_digit(FB& fb, int x,int y, int d, int s, const Pix& col){
    if (d<0||d>9) return;
    for (int row=0; row<5; ++row){
        for (int colb=0; colb<3; ++colb){
            if (DIGITS[d][row] & (1<<(2-colb))){
                for (int yy=0; yy<s; ++yy)
                    for (int xx=0; xx<s; ++xx)
                        fb.px(x + colb*s + xx, y + row*s + yy, col);
            }
        }
    }
}
static void draw_number(FB& fb, int x,int y, int value, int s, const Pix& col){
    // left-align
    std::string snum = std::to_string(value);
    int cx = x;
    for (char ch : snum){
        draw_digit(fb, cx, y, ch-'0', s, col);
        cx += 4*s; // 3*s + 1*s spacing
    }
}

// ------------------------------ Clock geometry ------------------------------
struct ClockGeom {
    int cx, cy;         // clock center
    int rFace;          // face radius (white)
    int rRingOut;       // outer black ring
    int rRingIn;        // inner clear radius (inside ring)
    int rCatHead;       // head radius
};

static ClockGeom layout_for_canvas(int W, int H){
    ClockGeom g{};
    g.cx = W/2;
    // Clock occupies the lower 60%, cat head sits above
    g.rFace = std::min(W, H) * 3 / 10; // ~30% of min dimension
    g.rRingOut = (int)(g.rFace * 1.14f);
    g.rRingIn  = (int)(g.rFace * 0.98f);
    g.cy = H*3/5;
    g.rCatHead = (int)(g.rFace * 0.95f);
    return g;
}

// ------------------------------ Main ------------------------------
int main(int argc, char** argv){
    // Defaults
    int W=960, H=1200, FPS=30; float seconds=8.0f; bool swapuv=false;
    if (argc >= 2) W = std::max(320, std::atoi(argv[1]));
    if (argc >= 3) H = std::max(320, std::atoi(argv[2]));
    if (argc >= 4) FPS = std::max(10,  std::atoi(argv[3]));
    if (argc >= 5) seconds = std::max(1.0f, std::strtof(argv[4], nullptr));
    for (int i=1;i<argc;++i){ if(std::string(argv[i])=="--swapuv") swapuv=true; }

    const int FRAMES = (int)std::floor(seconds * FPS);

    // Establish start time = local wall clock (with sub-second)
    using clock = std::chrono::system_clock;
    auto start_tp = clock::now(); // for sub-second sweeping
    std::time_t tt = clock::to_time_t(start_tp);
    std::tm local_tm = *std::localtime(&tt);

    Y4M writer("cat_clock.y4m", W, H, FPS, swapuv);
    FB fb(W,H);

    // Precompute colors
    const Pix BG_TOP = COL_GRAY(250), BG_BOT = COL_GRAY(215);
    const Pix INK    = COL_BLACK;
    const Pix FACE   = COL_WHITE;
    const Pix DARK   = COL_GRAY(40);

    ClockGeom G = layout_for_canvas(W,H);

    for (int n=0; n<FRAMES; ++n){
        // --- time for this frame ---
        auto tp = start_tp + std::chrono::milliseconds((long long)(1000.0 * n / FPS));
        std::time_t tpf = clock::to_time_t(tp);
        std::tm tm = *std::localtime(&tpf);
        // Add fractional seconds from chrono
        double subsecs = std::chrono::duration<double>(tp - clock::from_time_t(tpf)).count();
        double sec  = tm.tm_sec + subsecs;
        double min  = tm.tm_min + sec/60.0;
        double hour = (tm.tm_hour%12) + min/60.0;

        // --- background ---
        fb.vgrad(BG_TOP, BG_BOT);

        // --- clock: white face + black ring ---
        circle_fill(fb, G.cx, G.cy, G.rFace, FACE);
        ring(fb, G.cx, G.cy, G.rRingOut, G.rRingIn, INK);

        // --- numbers 1..12 (tiny pixel font) ---
        int rNum = (int)(G.rFace * 0.72f);
        int sFont = std::max(1, G.rFace / 35);
        for (int k=1;k<=12;++k){
            float ang = -M_PI/2 + k*(M_PI/6); // 12 at top, clockwise
            int nx = G.cx + (int)std::round(rNum * std::cos(ang));
            int ny = G.cy + (int)std::round(rNum * std::sin(ang));
            // center the text roughly
            int wDigits = (int)std::to_string(k).size() * (3*sFont + 1*sFont) - 1*sFont;
            draw_number(fb, nx - wDigits/2, ny - 2*sFont, k, sFont, INK);
        }

        // --- tick marks ---
        for (int k=0;k<60;++k){
            float ang = -M_PI/2 + k*(M_PI/30);
            int r1 = (k%5==0)? (int)(G.rFace*0.88f) : (int)(G.rFace*0.94f);
            int r2 = (int)(G.rFace*0.98f);
            int x1 = G.cx + (int)std::round(r1*std::cos(ang));
            int y1 = G.cy + (int)std::round(r1*std::sin(ang));
            int x2 = G.cx + (int)std::round(r2*std::cos(ang));
            int y2 = G.cy + (int)std::round(r2*std::sin(ang));
            line_thick(fb, x1,y1,x2,y2, (k%5==0)? 3.0f : 1.5f, INK);
        }

        // --- cat head (black silhouette), ears, eyes, bow, paws, tail ---
        int hx = G.cx, hy = G.cy - (int)(G.rFace*1.35f);
        circle_fill(fb, hx, hy, G.rCatHead, INK);

        // ears (triangles)
        float eOffset = G.rCatHead*0.5f, eH = G.rCatHead*0.9f, eW = G.rCatHead*0.55f;
        tri_fill(fb, hx - eOffset, hy - G.rCatHead*0.2f,  hx - eOffset - eW*0.3f, hy - eH,  hx - eOffset + eW*0.3f, hy - eH, INK);
        tri_fill(fb, hx + eOffset, hy - G.rCatHead*0.2f,  hx + eOffset - eW*0.3f, hy - eH,  hx + eOffset + eW*0.3f, hy - eH, INK);

        // eye whites (big)
        int re = std::max(6, G.rCatHead/4);
        circle_fill(fb, hx - re*2, hy, re, FACE);
        circle_fill(fb, hx + re*2, hy, re, FACE);
        // pupils (black)
        circle_fill(fb, hx - re*2 + re/3, hy, re/2, INK);
        circle_fill(fb, hx + re*2 - re/3, hy, re/2, INK);

        // bow tie (simple)
        int by = hy + G.rCatHead*3/4;
        tri_fill(fb, hx - re*2, by, hx - re*4, by + re, hx - re*4, by - re, INK);
        tri_fill(fb, hx + re*2, by, hx + re*4, by + re, hx + re*4, by - re, INK);
        circle_fill(fb, hx, by, re/2, INK);

        // paws (sides)
        int pwY = G.cy - G.rFace/4, pr = std::max(4, G.rFace/8);
        circle_fill(fb, G.cx - G.rRingOut - pr/2, pwY, pr, INK);
        circle_fill(fb, G.cx + G.rRingOut + pr/2, pwY, pr, INK);

        // tail pendulum (anchor at bottom of ring)
        float tailA = 0.35f * std::sin(2*M_PI * (sec/2.0)); // swing ~2s period
        int tx0 = G.cx;
        int ty0 = G.cy + G.rRingOut - 2;
        int tLen = G.rFace; float tthick=6.0f;
        int tx1 = tx0 + (int)std::round(tLen * std::sin(tailA));
        int ty1 = ty0 + (int)std::round(tLen * std::cos(tailA));
        line_thick(fb, tx0,ty0, tx1,ty1, tthick, INK);
        circle_fill(fb, tx1,ty1, (int)(tthick*0.9f), INK);

        // --- hands ---
        auto angle_sec   = float(-M_PI/2 + (sec/60.0)*2*M_PI);
        auto angle_min   = float(-M_PI/2 + (min/60.0)*2*M_PI);
        auto angle_hour  = float(-M_PI/2 + (hour/12.0)*2*M_PI);

        auto draw_hand = [&](float ang, float L, float thick, const Pix& col){
            float x1 = G.cx + L*std::cos(ang);
            float y1 = G.cy + L*std::sin(ang);
            line_thick(fb, (float)G.cx,(float)G.cy, x1,y1, thick, col);
        };

        draw_hand(angle_hour,  G.rFace * 0.55f, 6.0f, INK);
        draw_hand(angle_min,   G.rFace * 0.82f, 4.0f, INK);
        draw_hand(angle_sec,   G.rFace * 0.90f, 2.4f, COL_RED);
        circle_fill(fb, G.cx, G.cy, std::max(3, G.rFace/25), COL_RED);

        // --- finish frame ---
        writer.frame(fb.Y, fb.Cb, fb.Cr);
    }

    std::cout << "Wrote cat_clock.y4m ("<<W<<"x"<<H<<" @"<<FPS<<" fps, "<<FRAMES<<" frames)\n";
    return 0;
}
