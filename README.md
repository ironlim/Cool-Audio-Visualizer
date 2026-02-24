# Cool-Audio-Visualizer by IronLim

A high-performance, real-time audio visualizer built with **C++** and **raylib**. It captures system audio via loopback and renders a dynamic, symmetric circular spectrum.

## Features

* **Audio Reactive:** Uses FFT (Fast Fourier Transform) via FFTW3 for precise frequency analysis.
* **Highly Customizable:**
    * **Text & Icons:** Custom center display with support for multiple lines and icons.
    * **Visual Effects:** Toggleable particles, motion trails, bass-sync shake, and background flashing.
    * **Live Tuning:** Built-in UI (raygui) to adjust symmetry, radius, rotation speed, and colors on the fly.
* **Persistence:** Automatically saves and loads your setup via `config.ini`.
* **User Friendly:** Supports F11 for seamless fullscreen and drag-and-drop features.

## Controls

* **F11:** Toggle Fullscreen mode.
* **Gear Icon:** Open/Close the settings panel.
* **Save/Reset:** Quickly store your favorite configurations.

## Prerequisites & Building

This project is developed using **Visual Studio 2026 (v145)** and manages dependencies through **vcpkg**.

### Dependencies
Ensure the following are installed via vcpkg:
* `raylib`
* `fftw3`
* `glfw3`

### Linker Configuration
The following libraries are required in your project properties (Linker -> Input):
`raylib.lib`, `glfw3.lib`, `fftw3.lib` (if using external FFTW), `winmm.lib`, `gdi32.lib`, `opengl32.lib`, `shell32.lib`, `user32.lib`.

## Credits

* **Developer:** Lim Weng Ming (Iron Lim)
* **Libraries:** [raylib](https://github.com/raysan5/raylib), [miniaudio](https://github.com/mackron/miniaudio), [fftw3](https://www.fftw.org/)
