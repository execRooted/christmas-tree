# Matrix Christmas Tree

A colorful, animated 3D Christmas tree for the terminal. It combines a Matrix-style rain effect, rotating ornaments, falling snow, fireworks, and a Christmas countdown in a single C++17 program.

![Matrix Christmas Tree](picture.png)

## Features

- Animated 3D-style Christmas tree rendered entirely in ANSI terminal graphics
- Eight animated light modes
- Five color themes
- Fireworks, waves, rain, snow, and glitch effects
- Interactive HUD and keyboard controls
- Christmas countdown
- Resizes with the terminal window

## Requirements

- A C++17 compiler
- A terminal with ANSI escape code and 24-bit color support
- A window of at least roughly 20 x 12 cells for the smallest display

For the full experience, use a maximized terminal and enable a monospace font and a 24-bit color theme.

## Build

### Windows with MinGW-w64

```bash
x86_64-w64-mingw32-g++ -O2 -std=c++17 -static main.cpp -o matrix_tree.exe
```

A prebuilt 64-bit Windows executable is included as `matrix_tree.exe`.

### Windows with MSVC

```cmd
cl /O2 /EHsc /std:c++17 main.cpp /Fe:matrix_tree.exe
```

### Linux or macOS

```bash
g++ -O2 -std=c++17 main.cpp -o matrix_tree
```

## Run

### Windows

```cmd
matrix_tree.exe
```

### Linux or macOS

```bash
./matrix_tree
```

Press `Q` or `Esc` to exit.

## Controls

| Key | Action |
| --- | --- |
| `Space` | Cycle light modes |
| `C` | Change color theme |
| `F` | Launch fireworks |
| `W` | Add a wave effect |
| `G` | Trigger a glitch |
| `R` | Change rain density |
| `V` | Change animation speed |
| `P` | Pause or resume |
| `Q` / `Esc` | Quit |
