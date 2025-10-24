// y4m_anim.cpp
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using std::uint8_t;
static inline float clamp01(float v){ return std::fmax(0.0f, std::fmin(1.0f, v)); }
static inline uint8_t Y_tv(float v){                      // map [0..1] -> TV-range Y (16..235)
    float y = 16.0f + 219.0f * clamp01(v);
    return static_cast<uint8_t>(std::lround(y));
}
static inline uint8_t C_tv(float v){                      // map [0..1] -> TV-range C (16..240), 0.5->128
    float c = 128.0f + 224.0f * (clamp01(v) - 0.5f);
    c = std::fmax(16.0f, std::fmin(240.0f, c));
    return static_cast<uint8_t>(std::lround(c));
}

enum class Effect { Plasma, ChromaSwirl, RadialRipples, BreathingLuma };

Effect parse_effect(const std::string& s){
    if (s == "plasma") return Effect::Plasma;
    if (s == "swirl" || s == "chroma-swirl") return Effect::ChromaSwirl;
    if (s == "ripples" || s == "radial-ripples") return Effect::RadialRipples;
    if (s == "breathe" || s == "breathing-luma") return Effect::BreathingLuma;
    throw std::runtime_error("unknown effect: " + s);
}

// Fill one C444 frame (Y, Cb, Cr) at time t (seconds)
void fill_frame(Effect eff, float t, int W, int H,
                std::vector<uint8_t>& Y, std::vector<uint8_t>& Cb, std::vector<uint8_t>& Cr)
{
    const float cx = (W - 1) * 0.5f, cy = (H - 1) * 0.5f;
    const float invW = 1.0f / float(W), invH = 1.0f / float(H);

    for (int j = 0; j < H; ++j){
        for (int i = 0; i < W; ++i){
            const int idx = j * W + i;
            const float x = float(i), y = float(j);
            const float nx = (x - cx) * invW;               // roughly [-0.5..0.5]
            const float ny = (y - cy) * invH;
            const float r  = std::sqrt(nx*nx + ny*ny);
            const float ang = std::atan2(ny, nx);           // [-pi..pi]

            float yv=0.5f, cbv=0.5f, crv=0.5f;

            switch (eff){
                case Effect::Plasma: {
                    // Layered sines in x, y, radius + slow hue rotation
                    float p = ( std::sin(x*0.045f + t*2.2f)
                              + std::sin(y*0.052f - t*1.7f)
                              + std::sin(10.0f * r + t*1.1f) ) / 3.0f;
                    yv  = 0.5f + 0.45f * p;
                    float hue = ang + t*0.8f;
                    cbv = 0.5f + 0.45f * std::sin(hue);
                    crv = 0.5f + 0.45f * std::cos(hue);
                } break;

                case Effect::ChromaSwirl: {
                    // Bright center fading outward; chroma wheel orbits over time
                    yv  = 0.75f - 0.45f * std::fmin(r * 2.0f, 1.0f);
                    float hue = 6.0f * r + t*2.0f;           // spirals with radius
                    cbv = 0.5f + 0.48f * std::sin(hue + ang);
                    crv = 0.5f + 0.48f * std::cos(hue - ang);
                } break;

                case Effect::RadialRipples: {
                    // Concentric ripples in luma; chroma in quadrature
                    float k = 22.0f, w = 3.2f;               // spatial freq, angular speed
                    float atten = 1.0f / (1.0f + 3.0f * r);
                    float phase = k * r - w * t;
                    yv  = 0.5f + 0.48f * std::sin(phase) * atten;
                    cbv = 0.5f + 0.40f * std::sin(phase + 1.5707963f) * atten;   // +90°
                    crv = 0.5f + 0.40f * std::sin(phase + 3.1415926f) * atten;   // +180°
                } break;

                case Effect::BreathingLuma: {
                    // Gentle global breathing with a spatial phase to avoid flatness
                    float base = 0.55f + 0.15f * std::sin(t * 1.6f);
                    float ph   = 4.0f*(nx+ny) + t*1.2f;
                    yv  = clamp01(base + 0.30f * std::sin(ph));
                    cbv = 0.5f;  // chroma fixed
                    crv = 0.5f;
                } break;
            }

            Y [idx] = Y_tv (yv);
            Cb[idx] = C_tv (cbv);
            Cr[idx] = C_tv (crv);
        }
    }
}

int main(int argc, char** argv){
    try{
        // Defaults
        std::string effect    = "plasma";
        std::string outPath   = "anim.y4m";
        int         W         = 800;
        int         H         = 600;
        float       seconds   = 3.0f;
        int         FPS       = 30;
        bool        swapUV    = false;   // if true, write Y,Cr,Cb (for viewers expecting swapped planes)

        // CLI: effect outPath [W H seconds FPS [swapuv]]
        if (argc >= 2) effect  = argv[1];
        if (argc >= 3) outPath = argv[2];
        if (argc >= 5){ W = std::atoi(argv[3]); H = std::atoi(argv[4]); }
        if (argc >= 6) seconds = std::strtof(argv[5], nullptr);
        if (argc >= 7) FPS     = std::atoi(argv[6]);
        if (argc >= 8) swapUV  = (std::strcmp(argv[7], "swapuv") == 0);

        if (W <= 0 || H <= 0 || FPS <= 0 || seconds <= 0.0f)
            throw std::runtime_error("invalid W/H/FPS/seconds");

        Effect eff = parse_effect(effect);
        const int frames = static_cast<int>(std::floor(FPS * seconds));

        std::ofstream f(outPath, std::ios::binary);
        if (!f) throw std::runtime_error("failed to open output file: " + outPath);
        f.exceptions(std::ios::badbit);  // throw on fatal I/O errors

        // Y4M header: progressive, 1:1 aspect, 4:4:4
        f << "YUV4MPEG2 W" << W << " H" << H << " F" << FPS << ":1 Ip A1:1 C444\n";

        std::vector<uint8_t> Y (W*H), Cb(W*H), Cr(W*H);

        for (int n = 0; n < frames; ++n){
            float t = float(n) / float(FPS);
            fill_frame(eff, t, W, H, Y, Cb, Cr);
            f << "FRAME\n";
            f.write(reinterpret_cast<const char*>(Y.data()),  Y.size());
            if (swapUV){
                f.write(reinterpret_cast<const char*>(Cr.data()), Cr.size()); // Y,Cr,Cb
                f.write(reinterpret_cast<const char*>(Cb.data()), Cb.size());
            } else {
                f.write(reinterpret_cast<const char*>(Cb.data()), Cb.size()); // Y,Cb,Cr (spec order)
                f.write(reinterpret_cast<const char*>(Cr.data()), Cr.size());
            }
        }

        std::cout << "Wrote " << frames << " frames to " << outPath
                  << " (" << W << "x" << H << " @ " << FPS << "fps)\n";
        return 0;
    } catch(const std::exception& e){
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
}
