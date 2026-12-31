# PSBULB - real-time Mandelbulb for APJ-OS

`PSBULB.PRG` explores the power-8 Mandelbulb, the 3D relative of the
Mandelbrot set, ray-marched in double precision on the FPU in a resizable
GEM window, in 16- or 32-bit colour. It draws coarse while you move and
refines to full resolution in the background, so the desktop stays live.

Binary only: the source is not published. The program is in
[pistorm-atari-jit](https://github.com/gotaproblem/pistorm-atari-jit), `configs/gem-binaries`.

## Needs

- A 68020 or later with an FPU (68881/2, 68040, 68060, or the JIT's 68040
  with FPU). It checks at start-up and says so rather than crashing.
- A 16- or 32-bit colour screen mode (APJ-OS on fVDI).

It uses only add, subtract, multiply, divide, compare and square root on the
FPU. The power-8 step is in its trig-free form and the log is computed in
software, so nothing the 68040 lacks in hardware (FSIN, FLOGN, ...) is used.

## Use

Copy `PSBULB.PRG` anywhere (APJ-OS keeps its PS apps in
`S:\APJ-OS\NATFEATS`) and run it.

| Mouse | |
|---|---|
| Left drag | Turn the bulb (the camera orbits its pivot) |
| Left hold (still, 150 ms) | Fly towards the point under the pointer |
| Shift + left hold | Fly back out |
| Left click | Fly half way in |
| Wheel | Fly in / out |

| Key | |
|---|---|
| Arrows | Turn 15 degrees |
| `+` `-` | Fly in / out along the view |
| Home, `R` | The start view |
| `[` `]` | Fewer / more fractal iterations (detail, and cost) |
| `C` | Next palette |
| `B` | Benchmark: the start view at full resolution and 8 iterations, timed |
| `Q`, Esc | Quit |

The status line shows the camera, its pivot distance, the iterations and the
palette, then the time the picture took, rays a second and millions of
distance estimates a second (M DE/s).

On a Pi 5 under APJ-OS: the full-screen start view in 16.2 s, 111,716 rays a
second.
