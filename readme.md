Simple playground project to explore the [YUV4MPEG2](https://wiki.multimedia.cx/index.php?title=YUV4MPEG2).

![as](./donut.gif)


g++ -std=c++17 -O2 -o donut_y4m yuv4mpeg2.cpp && ./donut_y4m
# usage ./donut_y4m [WIDTH HEIGHT FPS SECONDS [K2]] [--fit] [--grayscale] [--swapuv]
./donut_y4m 960 720 30 3 6 --fit          # 3s clip, auto-fit each frame
./donut_y4m 800 600 30 2 8 --grayscale    # grayscale Y only
ffplay -autoexit donut.y4m

clang++ -std=c++17 -O2 -o y4m_anim y4m_anim.cpp

# usage: ./y4m_anim <effect> <out.y4m> [W H seconds FPS [swapuv]]
./y4m_anim plasma out.y4m 800 600 3 30        # plasma
./y4m_anim chroma-swirl swirl.y4m 960 540 4 60
./y4m_anim radial-ripples ripples.y4m
./y4m_anim breathing-luma breathe.y4m 1280 720 5 30 swapuv

# install ffmpeg once:  brew install ffmpeg
ffplay -autoexit out.y4m

## export
### 1) Generate palette (better colors)
ffmpeg -i donut.y4m -vf "fps=30,scale=640:-1:flags=lanczos,palettegen" -y palette.png
### 2) Use palette to make GIF
ffmpeg -i donut.y4m -i palette.png -lavfi "fps=30,scale=640:-1:flags=lanczos [x]; [x][1:v] paletteuse=dither=bayer:bayer_scale=5" -y donut.gif


# terminal animation

./donut [WIDTH HEIGHT [FPS [K2]]] [--fit]
# examples
./donut 80 24 -f
./donut 100 28 30 10 --fit
./donut 120 35 60 6


# catClock
# Build (macOS/Linux):
clang++ -std=c++17 -O2 cat_clock_y4m.cpp -o cat_clock_y4m

# Run:
./cat_clock_y4m [WIDTH HEIGHT FPS SECONDS] [--swapuv]
# examples
./cat_clock_y4m                     # 960x1200, 30 fps, 8 s
./cat_clock_y4m 720 900 24 6        # smaller, 24 fps, 6 s
./cat_clock_y4m 960 1200 30 8 --swapuv   # if your viewer expects Y,Cr,Cb

ffplay -autoexit cat_clock.y4m