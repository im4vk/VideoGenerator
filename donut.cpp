// dotted_donut_terminal.cpp
// Build:  clang++ -std=c++17 -O2 dotted_donut_terminal.cpp -o donut
// Run:    ./donut [WIDTH HEIGHT [FPS [K2]]] [--fit]

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

struct Config {
    int   width  = 120;     // console columns
    int   height = 35;      // console rows
    int   fps    = 60;      // target fps
    // Torus + camera
    float R1     = 0.75f;   // tube radius
    float R2     = 2.10f;   // ring radius
    float K2     = 6.0f;    // camera distance (+z). Bigger -> smaller donut
    // Sampling (coarser = more "dotted")
    float dTheta = 0.16f;   // around torus
    float dPhi   = 0.12f;   // around tube
    // Spin speed (deg/sec)
    float degA   = 58.0f;   // around X
    float degB   = 26.0f;   // around Z
    bool  fit    = false;   // auto-fit per frame
} cfg;

static inline void fast_io(){ std::ios::sync_with_stdio(false); std::cin.tie(nullptr); }

// show/hide cursor safely
struct CursorGuard {
    CursorGuard(){ std::cout << "\x1b[?25l"; }
    ~CursorGuard(){ std::cout << "\x1b[?25h" << std::flush; }
};
static void on_sigint(int){ std::cout << "\x1b[?25h\x1b[0m\x1b[H\n" << std::flush; std::exit(0); }

int main(int argc, char** argv) {
    fast_io();

    // Parse optional args
    if (argc >= 2) cfg.width  = std::max(20, std::atoi(argv[1]));
    if (argc >= 3) cfg.height = std::max(10, std::atoi(argv[2]));
    if (argc >= 4) cfg.fps    = std::max(10, std::atoi(argv[3]));
    if (argc >= 5) cfg.K2     = std::max(1,  std::atoi(argv[4]));
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--fit" || std::string(argv[i]) == "-f") cfg.fit = true;
    }

    // Adjust sampling a bit when very small
    float wref = std::max(60, cfg.width);
    float scale = 120.0f / wref;
    cfg.dTheta = std::clamp(0.16f * scale, 0.08f, 0.40f);
    cfg.dPhi   = std::clamp(0.12f * scale, 0.06f, 0.35f);

    CursorGuard guard;
    std::signal(SIGINT, on_sigint);
    std::cout << "\x1b[2J" << std::flush; // clear once

    const float char_aspect = float(cfg.width) / float(cfg.height);
    const float sceneR = cfg.R1 + cfg.R2;       // used for initial constant scale
    const float marginX = 1.0f, marginY = 1.0f; // cells of padding

    // Baseline constant K1 (used when --fit is off)
    const float fitX0 = (cfg.width  * 0.5f - marginX) / (char_aspect * sceneR);
    const float fitY0 = (cfg.height * 0.5f - marginY) / (sceneR);
    const float K1_const = std::max(0.0f, std::min(fitX0, fitY0));

    const std::string dots = " .oO@"; // 5 brightness levels

    std::vector<char>  frame(cfg.width * cfg.height, ' ');
    std::vector<float> zbuf (cfg.width * cfg.height, 0.0f);

    // simple headlight-ish light
    const float Lx=0.0f, Ly=0.9f, Lz=-0.6f;
    const float Lnorm = 1.0f / std::sqrt(Lx*Lx + Ly*Ly + Lz*Lz);

    using clock = std::chrono::steady_clock;
    const auto frameDur = std::chrono::milliseconds(1000 / cfg.fps);
    auto last = clock::now();
    float Adeg = 0.0f, Bdeg = 0.0f;

    while (true) {
        auto start = clock::now();
        float dt = std::chrono::duration<float>(start - last).count();
        last = start;
        if (dt > 0.25f) dt = 1.0f / cfg.fps; // if paused/stalled, keep motion smooth

        Adeg += cfg.degA * dt;
        Bdeg += cfg.degB * dt;

        std::fill(frame.begin(), frame.end(), ' ');
        std::fill(zbuf.begin(),  zbuf.end(),  0.0f);

        const float A = Adeg * float(M_PI)/180.0f;
        const float B = Bdeg * float(M_PI)/180.0f;
        const float sinA = std::sin(A), cosA = std::cos(A);
        const float sinB = std::sin(B), cosB = std::cos(B);

        // 1) If FIT mode, compute per-frame K1 that guarantees no clipping
        float K1 = K1_const;
        if (cfg.fit) {
            float sX = 0.0f, sY = 0.0f; // maxima of |xz*ooz*char_aspect| and |yz*ooz|
            for (float theta = 0.0f; theta < 2*M_PI; theta += cfg.dTheta) {
                const float ct = std::cos(theta), st = std::sin(theta);
                for (float phi = 0.0f; phi < 2*M_PI; phi += cfg.dPhi) {
                    const float cp = std::cos(phi), sp = std::sin(phi);
                    float circlex = cfg.R2 + cfg.R1 * cp;
                    float x = circlex * ct;
                    float y = circlex * st;
                    float z = cfg.R1 * sp;

                    // rotate X then Z (positions only for fit)
                    float yx =  y * cosA - z * sinA;
                    float zx =  y * sinA + z * cosA;
                    float xz =  x * cosB - yx * sinB;
                    float yz =  x * sinB + yx * cosB;
                    float zz =  zx;

                    float ooz = 1.0f / (cfg.K2 + zz);
                    sX = std::max(sX, std::abs(xz * ooz * char_aspect));
                    sY = std::max(sY, std::abs(yz * ooz));
                }
            }
            // compute K1 so both axes fit inside the viewport with margins
            float kx = (cfg.width  * 0.5f - marginX) / (sX > 1e-8f ? sX : 1e-8f);
            float ky = (cfg.height * 0.5f - marginY) / (sY > 1e-8f ? sY : 1e-8f);
            K1 = std::max(0.0f, std::min(kx, ky));
        }

        // 2) Render with z-buffer & lighting
        for (float theta = 0.0f; theta < 2*M_PI; theta += cfg.dTheta) {
            const float ct = std::cos(theta), st = std::sin(theta);
            for (float phi = 0.0f; phi < 2*M_PI; phi += cfg.dPhi) {
                const float cp = std::cos(phi), sp = std::sin(phi);

                // torus point (object space)
                float circlex = cfg.R2 + cfg.R1 * cp;
                float x = circlex * ct;
                float y = circlex * st;
                float z = cfg.R1 * sp;

                // normal (object space)
                float nx = ct * cp;
                float ny = st * cp;
                float nz = sp;

                // rotate around X (A)
                float yx  =  y * cosA - z * sinA;
                float zx  =  y * sinA + z * cosA;
                float nyx = ny * cosA - nz * sinA;
                float nzx = ny * sinA + nz * cosA;

                // rotate around Z (B)
                float xz  =  x * cosB - yx * sinB;
                float yz  =  x * sinB + yx * cosB;
                float nxz = nx * cosB - nyx * sinB;
                float nyz = nx * sinB + nyx * cosB;
                float zz  =  zx;

                // projection with (possibly fitted) K1
                float ooz = 1.0f / (cfg.K2 + zz);
                int   xp  = int(cfg.width  / 2.0f + (K1 * ooz) * xz * char_aspect);
                int   yp  = int(cfg.height / 2.0f - (K1 * ooz) * yz);
                if (xp < 0 || xp >= cfg.width || yp < 0 || yp >= cfg.height) continue;

                // lambert (front faces)
                float L = (nxz*Lx + nyz*Ly + nzx*Lz) * Lnorm;
                if (L <= 0.0f) continue;

                int idx = xp + yp * cfg.width;
                if (ooz > zbuf[idx]) {
                    zbuf[idx] = ooz;
                    // pick brightness char
                    int level = std::min<int>(dots.size()-1, int(L * (dots.size()-1) + 0.5f));
                    frame[idx] = dots[level];
                }
            }
        }

        // 3) Print exactly one frame (no spam): cursor home + buffer + flush
        std::string out;
        out.reserve(cfg.width * (cfg.height + 1));
        for (int y = 0; y < cfg.height; ++y) {
            out.append(&frame[y * cfg.width], cfg.width);
            out.push_back('\n');
        }
        std::cout << "\x1b[H" << out << std::flush;

        // pace
        using clock = std::chrono::steady_clock;
        auto elapsed = clock::now() - start;
        auto frameDur = std::chrono::milliseconds(1000 / cfg.fps);
        if (elapsed < frameDur) std::this_thread::sleep_for(frameDur - elapsed);
    }
}
