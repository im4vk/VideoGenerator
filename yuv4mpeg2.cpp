// donut_y4m.cpp
// Build (macOS/Linux):
//   clang++ -std=c++17 -O2 donut_y4m.cpp -o donut_y4m
//
// Writes a rotating torus to YUV4MPEG2 (C444) using colored pixels based on brightness.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using std::uint8_t;

struct Config {
    int   W = 960, H = 720, FPS = 30;
    float seconds = 5.0f;
    // Torus + camera
    float R1 = 0.75f;     // tube radius
    float R2 = 2.10f;     // ring radius
    float K2 = 6.0f;      // camera distance (+z). Bigger -> smaller donut
    // Sampling (coarser = more “dotted” look)
    float dTheta = 0.10f; // around torus
    float dPhi   = 0.18f; // around tube
    int   dotR   = 2;     // disc radius in pixels
    // Spin (deg/sec)
    float degA = 58.0f;   // around X
    float degB = 26.0f;   // around Z
    // Options
    bool  fit        = false;   // auto-fit per frame
    bool  grayscale  = false;   // force Y only
    bool  swapUV     = false;   // write Y,Cr,Cb (if your viewer expects swapped UV)
} C;

struct Y4MWriter {
    std::ofstream f;
    int W, H, FPS; bool swapUV;
    Y4MWriter(const std::string& path, int w, int h, int fps, bool swap)
        : W(w), H(h), FPS(fps), swapUV(swap)
    {
        f.open(path, std::ios::binary);
        if (!f) throw std::runtime_error("Failed to open " + path);
        f << "YUV4MPEG2 W" << W << " H" << H << " F" << FPS << ":1 Ip A1:1 C444\n";
    }
    void frame(const std::vector<uint8_t>& Y,
               const std::vector<uint8_t>& Cb,
               const std::vector<uint8_t>& Cr)
    {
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

static inline float clamp01(float v){ return std::max(0.0f, std::min(1.0f, v)); }
static inline uint8_t Y_tv(float v01){                 // map [0..1] -> TV-range Y (16..235)
    float y = 16.0f + 219.0f * clamp01(v01);
    return (uint8_t)std::lround(y);
}
static inline uint8_t C_tv(float c){                   // map centered [-0.5..0.5] -> TV C (16..240)
    float v = 128.0f + 224.0f * std::max(-0.5f, std::min(0.5f, c));
    v = std::max(16.0f, std::min(240.0f, v));
    return (uint8_t)std::lround(v);
}

// HSV (0..360, 0..1, 0..1) -> RGB (0..255)
static inline void hsv_to_rgb(float H, float S, float V, uint8_t& R, uint8_t& G, uint8_t& B) {
    H = std::fmod(std::max(0.0f, H), 360.0f);
    S = clamp01(S); V = clamp01(V);
    float C = V * S;
    float X = C * (1.0f - std::fabs(std::fmod(H/60.0f, 2.0f) - 1.0f));
    float m = V - C;
    float r=0,g=0,b=0;
    if      (H < 60)  { r=C; g=X; b=0; }
    else if (H < 120) { r=X; g=C; b=0; }
    else if (H < 180) { r=0; g=C; b=X; }
    else if (H < 240) { r=0; g=X; b=C; }
    else if (H < 300) { r=X; g=0; b=C; }
    else              { r=C; g=0; b=X; }
    R = (uint8_t)std::lround((r+m)*255.0f);
    G = (uint8_t)std::lround((g+m)*255.0f);
    B = (uint8_t)std::lround((b+m)*255.0f);
}

// BT.601 RGB->YCbCr (studio range)
static inline void rgb_to_ycbcr601(uint8_t r, uint8_t g, uint8_t b,
                                   uint8_t& Y, uint8_t& Cb, uint8_t& Cr)
{
    float rf=r, gf=g, bf=b;
    float y  = 16.0f  + (  65.738f*rf + 129.057f*gf +  25.064f*bf)/256.0f;
    float cb = 128.0f + (- 37.945f*rf -  74.494f*gf + 112.439f*bf)/256.0f;
    float cr = 128.0f + ( 112.439f*rf -  94.154f*gf -  18.285f*bf)/256.0f;
    Y  = (uint8_t)std::lround(std::max(16.0f, std::min(235.0f, y  )));
    Cb = (uint8_t)std::lround(std::max(16.0f, std::min(240.0f, cb )));
    Cr = (uint8_t)std::lround(std::max(16.0f, std::min(240.0f, cr )));
}

// Draw a filled disc with z-buffering into Y, Cb, Cr planes
static inline void draw_disc(int cx, int cy, float ooz,
                             uint8_t yv, uint8_t cbv, uint8_t crv,
                             int W, int H, int r,
                             std::vector<uint8_t>& Y,
                             std::vector<uint8_t>& Cb,
                             std::vector<uint8_t>& Cr,
                             std::vector<float>&   Z)
{
    int x0 = std::max(0, cx - r), x1 = std::min(W-1, cx + r);
    int y0 = std::max(0, cy - r), y1 = std::min(H-1, cy + r);
    int r2 = r*r;
    for (int y = y0; y <= y1; ++y) {
        int dy = y - cy; int dy2 = dy*dy;
        int row = y*W;
        for (int x = x0; x <= x1; ++x) {
            int dx = x - cx; if (dx*dx + dy2 > r2) continue;
            int idx = row + x;
            if (ooz > Z[idx]) { Z[idx] = ooz; Y[idx]=yv; Cb[idx]=cbv; Cr[idx]=crv; }
        }
    }
}

int main(int argc, char** argv){
    // -------- args --------
    if (argc >= 2) C.W       = std::max(64,  std::atoi(argv[1]));
    if (argc >= 3) C.H       = std::max(48,  std::atoi(argv[2]));
    if (argc >= 4) C.FPS     = std::max(10,  std::atoi(argv[3]));
    if (argc >= 5) C.seconds = std::max(0.1f,std::strtof(argv[4], nullptr));
    if (argc >= 6) C.K2      = std::max(1.0f,std::strtof(argv[5], nullptr));
    for (int i=1;i<argc;++i){
        std::string s = argv[i];
        if (s=="--fit"||s=="-f") C.fit = true;
        if (s=="--grayscale")    C.grayscale = true;
        if (s=="--swapuv")       C.swapUV = true;
    }

    const int frames = (int)std::floor(C.seconds * C.FPS);
    const float aspect = float(C.W)/float(C.H);
    const float marginX = 2.0f, marginY = 2.0f; // pixels of safety

    // Baseline constant K1 (when FIT off)
    const float sceneR = C.R1 + C.R2;
    const float fitX0 = (C.W*0.5f - marginX) / (sceneR);
    const float fitY0 = (C.H*0.5f - marginY) / (sceneR);
    const float K1_const = std::max(0.0f, std::min(fitX0, fitY0));

    // YUV buffers
    std::vector<uint8_t> Y(C.W*C.H), Cb(C.W*C.H), Cr(C.W*C.H);
    std::vector<float>   Z(C.W*C.H);

    // Light toward camera (slightly up)
    float Lx=0.0f, Ly=0.9f, Lz=-0.6f; {
        float ln = std::sqrt(Lx*Lx+Ly*Ly+Lz*Lz); Lx/=ln; Ly/=ln; Lz/=ln;
    }

    // Open writer
    Y4MWriter w("donut.y4m", C.W, C.H, C.FPS, C.swapUV);

    float Adeg=0.0f, Bdeg=0.0f;
    for (int n=0; n<frames; ++n) {
        // Clear frame: black background
        std::fill(Y.begin(),  Y.end(),  uint8_t(16));
        std::fill(Cb.begin(), Cb.end(), uint8_t(128));
        std::fill(Cr.begin(), Cr.end(), uint8_t(128));
        std::fill(Z.begin(),  Z.end(),  0.0f);

        float t = float(n)/float(C.FPS);
        Adeg += C.degA / float(C.FPS);
        Bdeg += C.degB / float(C.FPS);

        float A = Adeg * float(M_PI)/180.0f;
        float B = Bdeg * float(M_PI)/180.0f;
        float sinA=std::sin(A), cosA=std::cos(A);
        float sinB=std::sin(B), cosB=std::cos(B);

        // Optional per-frame FIT so nothing clips
        float K1 = K1_const;
        if (C.fit) {
            float sX = 0.0f, sY = 0.0f;
            for (float theta=0.0f; theta<2*M_PI; theta+=C.dTheta){
                float ct=std::cos(theta), st=std::sin(theta);
                for (float phi=0.0f; phi<2*M_PI; phi+=C.dPhi){
                    float cp=std::cos(phi), sp=std::sin(phi);
                    float circlex = C.R2 + C.R1*cp;
                    float x = circlex*ct;
                    float y = circlex*st;
                    float z = C.R1*sp;
                    // rotate
                    float yx =  y*cosA - z*sinA;
                    float zx =  y*sinA + z*cosA;
                    float xz =  x*cosB - yx*sinB;
                    float yz =  x*sinB + yx*cosB;
                    float zz =  zx;
                    float ooz = 1.0f / (C.K2 + zz);
                    sX = std::max(sX, std::abs(xz * ooz));
                    sY = std::max(sY, std::abs(yz * ooz));
                }
            }
            float kx = (C.W*0.5f - marginX) / (sX > 1e-8f ? sX : 1e-8f);
            float ky = (C.H*0.5f - marginY) / (sY > 1e-8f ? sY : 1e-8f);
            K1 = std::max(0.0f, std::min(kx, ky));
        }

        // Render
        const float ambient = 0.10f;
        for (float theta=0.0f; theta<2*M_PI; theta+=C.dTheta){
            float ct=std::cos(theta), st=std::sin(theta);
            for (float phi=0.0f; phi<2*M_PI; phi+=C.dPhi){
                float cp=std::cos(phi), sp=std::sin(phi);

                // point & normal (object space)
                float circlex = C.R2 + C.R1*cp;
                float x = circlex*ct;
                float y = circlex*st;
                float z = C.R1*sp;
                float nx = ct*cp, ny = st*cp, nz = sp;

                // rotate around X then Z
                float yx  = y*cosA - z*sinA;
                float zx  = y*sinA + z*cosA;
                float nyx = ny*cosA - nz*sinA;
                float nzx = ny*sinA + nz*cosA;

                float xz  =  x*cosB - yx*sinB;
                float yz  =  x*sinB + yx*cosB;
                float nxz = nx*cosB - nyx*sinB;
                float nyz = nx*sinB + nyx*cosB;
                float zz  =  zx;

                // projection
                float ooz = 1.0f / (C.K2 + zz);
                int   px  = int(C.W/2 + (K1 * ooz) * xz);
                int   py  = int(C.H/2 - (K1 * ooz) * yz);
                if (px < 0 || px >= C.W || py < 0 || py >= C.H) continue;

                // lighting (front faces)
                float L = nxz*Lx + nyz*Ly + nzx*Lz;
                if (L <= 0.0f) continue;
                float bright = ambient + (1.0f-ambient)*std::min(L, 1.0f);
                uint8_t yv, cbv=128, crv=128;

                if (C.grayscale) {
                    yv = Y_tv(bright);
                } else {
                    // Colorize by brightness: hue from bright (0..1) & a slow time offset
                    float hue = std::fmod(300.0f*bright + 60.0f*t*60.0f, 360.0f);
                    uint8_t R,G,B; hsv_to_rgb(hue, 0.9f, bright, R, G, B);
                    rgb_to_ycbcr601(R,G,B, yv, cbv, crv);
                }

                // draw a small disc with z-buffering
                int idx = py*C.W + px;
                if (ooz > Z[idx]) {
                    // center pixel first to keep dots dense
                    Z[idx]=ooz; Y[idx]=yv; Cb[idx]=cbv; Cr[idx]=crv;
                }
                // optional radius > 0
                if (C.dotR > 0) {
                    int r = C.dotR;
                    int x0 = std::max(0, px - r), x1 = std::min(C.W-1, px + r);
                    int y0 = std::max(0, py - r), y1 = std::min(C.H-1, py + r);
                    int r2 = r*r;
                    for (int yy=y0; yy<=y1; ++yy){
                        int dy=yy-py, dy2=dy*dy, row=yy*C.W;
                        for (int xx=x0; xx<=x1; ++xx){
                            int dx=xx-px; if (dx*dx + dy2 > r2) continue;
                            int j=row+xx;
                            if (ooz > Z[j]){ Z[j]=ooz; Y[j]=yv; Cb[j]=cbv; Cr[j]=crv; }
                        }
                    }
                }
            }
        }

        // Write frame
        w.frame(Y, Cb, Cr);
    }

    std::cout << "Wrote donut.y4m (" << C.W << "x" << C.H << " @" << C.FPS
              << " fps, " << frames << " frames)"
              << (C.fit ? " [fit]" : "") << (C.grayscale ? " [grayscale]" : " [color]")
              << (C.swapUV ? " [Y,Cr,Cb]" : " [Y,Cb,Cr]") << "\n";
    return 0;
}
