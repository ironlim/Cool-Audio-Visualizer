how it work:
it use miniaudio loopback to grab whatever sound is playing on ur pc (no mic needed).
then it run fft with fftw3 (2048 size, 256 bins) with hann window and some smoothing so the bars dont jump too crazy.
everything is draw with raylib and raygui for the settings menu, u can change radius, color theme, symmetry, trails, particles, bass shake/flash, center text/img and it save to config.ini.
there is also a simple glsl shader that do rgb glitch shift when the bass hit hard.
for the song name and album cover it use a background thread with windows media control api (winrt) to read whatever is playing like spotify every 0.5 sec.
