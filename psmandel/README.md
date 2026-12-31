# PSMANDEL - real-time Mandelbrot for APJ-OS

`PSMANDEL.PRG` explores the Mandelbrot set in a resizable GEM window, in
double precision on the FPU, in 16- or 32-bit colour. It draws coarse while
you move and refines to full resolution in the background, so the desktop
stays live.

Binary only: the source is not published. The program is in
[pistorm-atari-jit](https://github.com/gotaproblem/pistorm-atari-jit), `configs/gem-binaries`.

## Needs

- A 68020 or later with an FPU (68881/2, 68040, 68060, or the JIT's 68040
  with FPU). It checks at start-up and says so rather than crashing.
- A 16- or 32-bit colour screen mode (APJ-OS on fVDI).

It uses only add, subtract, multiply, divide and compare on the FPU - nothing
the 68040 lacks in hardware - so the same program runs on a real 68030+FPU,
68040 or 68060.

## Use

Copy `PSMANDEL.PRG` anywhere (APJ-OS keeps its PS apps in
`S:\APJ-OS\NATFEATS`) and run it.

| Mouse | |
|---|---|
| Left drag | Move the picture |
| Left hold (still, 150 ms) | Zoom in continuously towards the pointer |
| Shift + left hold | Zoom out |
| Left click | Zoom in 2x |
| Ctrl + left drag | Draw a box; let go and the box becomes the view |
| Wheel | Zoom about the pointer |

| Key | |
|---|---|
| `+` `-` | Zoom 2x about the centre |
| Arrows | Pan a quarter of the view |
| Home, `R` | Back to the whole set |
| `[` `]` | Halve / double the iteration limit |
| `A` | Automatic iteration limit (on at start) |
| `C` | Next palette; `,` `.` colour density |
| `B` | Benchmark: a fixed deep view at full resolution, timed |
| `O` `F` | A/B switches: the hand-written FPU loop, box filling (straight after `B` they re-run it) |
| `Q`, Esc | Quit |

The status line shows the position, zoom, iteration limit and palette, then
the time the picture took and the speed in Mit/s (millions of iterations a
second).

## How it's fast

- The inner loop is hand-written 68881 code that keeps every value in the
  FPU's registers.
- Box filling (Mariani-Silver): if the whole border of a box is in the set,
  so is its inside, which is then painted without being computed. Points in
  the set are the expensive ones, so this cuts most views 3-8x.
- No point is ever computed twice, and a drag moves what is already on the
  screen and computes only the strip that comes into view.

On a Pi 5 under APJ-OS: about 47 Mit/s; the FPU loop is worth 1.37x over the
compiler's, box filling 3.3x on views with the set in them.
