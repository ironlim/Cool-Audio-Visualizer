#if defined(_WIN32) || defined(_WIN64)
#define NOGDI
#define NOUSER
#define NOMINMAX
#endif

#if defined(_MSC_VER)
#define _CRT_SECURE_NO_WARNINGS
#pragma warning(disable: 4244)
#pragma warning(disable: 4305)
#pragma warning(disable: 4018)
#pragma warning(push, 0)
#pragma comment(linker, "/SUBSYSTEM:windows /ENTRY:mainCRTStartup")
#endif

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#if defined(_WIN32) || defined(_WIN64)
#undef PlaySound
#undef LoadImage
#undef DrawTextEx
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#endif

#include <iostream>
#include <vector>
#include <cmath>
#include <mutex>
#include <cstdlib>
#include <algorithm>
#include <fstream> 
#include <string>

#include "raylib.h"

#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

#include "fftw3.h"

struct VisualizerConfig {
    float baseRadius = 150.0f;
    float maxLineLength = 350.0f;
    float lineThickness = 4.0f;
    float smoothingFactor = 0.85f;

    float rotationSpeed = 0.5f;
    float symmetry = 2.0f;
    float colorTheme = 0.0f;

    bool enableTrails = true;
    float trailAlpha = 0.3f;

    bool enableParticles = true;
    float maxParticles = 600.0f;
    float particleSpeed = 400.0f;

    bool enableBassShake = true;
    float shakeThreshold = 180.0f;
    float maxShakeOffset = 15.0f;

    bool enableBassFlash = true;
    float flashIntensity = 0.4f;

    Color bgColor = { 10, 12, 18, 255 };

    char centerText[128] = "IRON LIM/CLAD";
    char imagePath[512] = "";
    float imageScale = 1.0f;
};

std::string EncodeString(const char* str) {
    std::string s = str;
    if (s.empty()) return "EMPTY_VAL";
    for (char& c : s) { if (c == ' ') c = '_'; }
    return s;
}

void DecodeString(const std::string& str, char* dest, int maxSize) {
    if (str == "EMPTY_VAL") {
        dest[0] = '\0';
        return;
    }
    std::string s = str;
    for (char& c : s) { if (c == '_') c = ' '; }
    TextCopy(dest, s.c_str());
}

void SaveConfig(const VisualizerConfig& c) {
    std::ofstream out("config.ini");
    if (out.is_open()) {
        out << c.baseRadius << "\n" << c.maxLineLength << "\n" << c.lineThickness << "\n"
            << c.smoothingFactor << "\n" << c.rotationSpeed << "\n" << c.symmetry << "\n"
            << c.colorTheme << "\n" << c.enableTrails << "\n" << c.trailAlpha << "\n"
            << c.enableParticles << "\n" << c.maxParticles << "\n" << c.particleSpeed << "\n"
            << c.enableBassShake << "\n" << c.shakeThreshold << "\n" << c.maxShakeOffset << "\n"
            << c.enableBassFlash << "\n" << c.flashIntensity << "\n"
            << (int)c.bgColor.r << "\n" << (int)c.bgColor.g << "\n" << (int)c.bgColor.b << "\n"
            << c.imageScale << "\n"
            << EncodeString(c.centerText) << "\n"
            << EncodeString(c.imagePath) << "\n";
    }
}

void LoadConfig(VisualizerConfig& c) {
    std::ifstream in("config.ini");
    if (in.is_open()) {
        int r, g, b;
        std::string txtStr, imgStr;
        if (in >> c.baseRadius >> c.maxLineLength >> c.lineThickness
            >> c.smoothingFactor >> c.rotationSpeed >> c.symmetry
            >> c.colorTheme >> c.enableTrails >> c.trailAlpha
            >> c.enableParticles >> c.maxParticles >> c.particleSpeed
            >> c.enableBassShake >> c.shakeThreshold >> c.maxShakeOffset
            >> c.enableBassFlash >> c.flashIntensity
            >> r >> g >> b >> c.imageScale >> txtStr >> imgStr)
        {
            c.bgColor = { (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
            DecodeString(txtStr, c.centerText, 128);
            DecodeString(imgStr, c.imagePath, 512);
        }
    }
}

Texture2D LoadCircularTexture(const char* path) {
    Image img = LoadImage(path);
    if (img.data == nullptr) return Texture2D{ 0 };

    int size = std::min(img.width, img.height);
    Rectangle cropRec = {
        (float)(img.width - size) / 2.0f,
        (float)(img.height - size) / 2.0f,
        (float)size,
        (float)size
    };
    ImageCrop(&img, cropRec);

    ImageResize(&img, 512, 512);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

    Image mask = GenImageColor(512, 512, BLANK);
    ImageDrawCircle(&mask, 256, 256, 256, WHITE);

    ImageAlphaMask(&img, mask);
    UnloadImage(mask);

    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);

    return tex;
}

const int FFT_SIZE = 2048;
const int NUM_BINS = 256;

std::vector<double> audio_input(FFT_SIZE, 0.0);
std::mutex audio_mutex;

struct Particle {
    Vector2 position;
    Vector2 velocity;
    float life;
    float maxLife;
    Color color;
    float size;
};

void data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    if (pInput == nullptr) return;
    const float* pSamples = (const float*)pInput;
    int numChannels = pDevice->capture.channels;
    std::lock_guard<std::mutex> lock(audio_mutex);
    int copy_frames = frameCount;
    if (copy_frames > FFT_SIZE) copy_frames = FFT_SIZE;
    for (int i = 0; i < FFT_SIZE - copy_frames; i++) {
        audio_input[i] = audio_input[i + copy_frames];
    }
    for (int i = 0; i < copy_frames; i++) {
        float sample = 0;
        for (int c = 0; c < numChannels; c++) {
            sample += pSamples[i * numChannels + c];
        }
        sample /= numChannels;
        audio_input[(FFT_SIZE - copy_frames) + i] = (double)sample;
    }
}

float GetRandomFloat(float min, float max) {
    return min + static_cast<float>(rand()) / (static_cast<float>(RAND_MAX / (max - min)));
}

Color GetThemeColor(int theme, float globalHue, float fraction, float intensity) {
    float h, s, v;
    if (theme == 0) {
        h = fmod(globalHue + fraction * 180.0f + intensity * 0.1f, 360.0f);
        s = 0.85f; v = 0.95f;
    }
    else if (theme == 1) {
        h = fmod(280.0f + fraction * 80.0f + intensity * 0.2f, 360.0f);
        if (h > 340.0f) h -= 160.0f;
        s = 0.9f; v = 1.0f;
    }
    else if (theme == 2) {
        h = fraction * 50.0f + intensity * 0.05f;
        if (h > 60.0f) h = 60.0f;
        s = 0.95f; v = 1.0f;
    }
    else {
        h = 180.0f + fraction * 60.0f + intensity * 0.05f;
        if (h > 260.0f) h = 260.0f;
        s = 0.85f; v = 0.95f;
    }
    if (h < 0.0f) h += 360.0f;
    return ColorFromHSV(h, s, v);
}

int main() {
    int screenWidth = 1280;
    int screenHeight = 720;

    VisualizerConfig config;
    LoadConfig(config);

    bool showSettings = false;
    bool textEditMode = false;

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(screenWidth, screenHeight, "Make by ironlim");
    SetTargetFPS(60);

    GuiLoadStyleDefault();
    GuiSetStyle(DEFAULT, TEXT_SIZE, 15);

    Texture2D centerImage = { 0 };
    bool hasImage = false;

    if (config.imagePath[0] != '\0' && FileExists(config.imagePath)) {
        centerImage = LoadCircularTexture(config.imagePath);
        hasImage = (centerImage.id != 0);
    }

    double* fft_in = (double*)fftw_malloc(sizeof(double) * FFT_SIZE);
    fftw_complex* fft_out = (fftw_complex*)fftw_malloc(sizeof(fftw_complex) * FFT_SIZE);
    fftw_plan plan = fftw_plan_dft_r2c_1d(FFT_SIZE, fft_in, fft_out, FFTW_ESTIMATE);

    std::vector<float> smoothed_spectrum(NUM_BINS, 0.0f);
    std::vector<Particle> particles;

    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_loopback);
    deviceConfig.capture.format = ma_format_f32;
    deviceConfig.dataCallback = data_callback;

    ma_device device;
    if (ma_device_init(NULL, &deviceConfig, &device) != MA_SUCCESS) {
        return -1;
    }
    ma_device_start(&device);

    float globalHueOffset = 0.0f;
    float globalRotation = 0.0f;

    while (!WindowShouldClose()) {
        bool forceClear = false;

        if (IsKeyPressed(KEY_F11)) {
            int monitor = GetCurrentMonitor();
            if (!IsWindowState(FLAG_WINDOW_UNDECORATED)) {
                SetWindowState(FLAG_WINDOW_UNDECORATED);
                SetWindowSize(GetMonitorWidth(monitor), GetMonitorHeight(monitor));
                SetWindowPosition(0, 0);
            }
            else {
                ClearWindowState(FLAG_WINDOW_UNDECORATED);
                SetWindowSize(1280, 720);
                SetWindowPosition(GetMonitorWidth(monitor) / 2 - 640, GetMonitorHeight(monitor) / 2 - 360);
            }
            forceClear = true;
        }

        if (IsWindowResized()) {
            screenWidth = GetScreenWidth();
            screenHeight = GetScreenHeight();
            forceClear = true;
        }

        if (IsFileDropped()) {
            FilePathList droppedFiles = LoadDroppedFiles();
            if (droppedFiles.count > 0) {
                const char* ext = GetFileExtension(droppedFiles.paths[0]);
                if (TextIsEqual(ext, ".png") || TextIsEqual(ext, ".jpg") || TextIsEqual(ext, ".jpeg")) {
                    TextCopy(config.imagePath, droppedFiles.paths[0]);
                    if (hasImage) UnloadTexture(centerImage);
                    centerImage = LoadCircularTexture(config.imagePath);
                    hasImage = (centerImage.id != 0);
                }
            }
            UnloadDroppedFiles(droppedFiles);
        }

        float dt = GetFrameTime();

        globalHueOffset += 30.0f * dt;
        if (globalHueOffset > 360.0f) globalHueOffset -= 360.0f;

        {
            std::lock_guard<std::mutex> lock(audio_mutex);
            for (int i = 0; i < FFT_SIZE; i++) {
                double multiplier = 0.5 * (1.0 - cos(2.0 * 3.14159265358979323846f * i / (FFT_SIZE - 1)));
                fft_in[i] = audio_input[i] * multiplier;
            }
        }

        fftw_execute(plan);

        float bassEnergy = 0.0f;
        float totalEnergy = 0.0f;

        for (int i = 0; i < NUM_BINS; i++) {
            double real = fft_out[i][0];
            double imag = fft_out[i][1];
            float magnitude = (float)sqrt(real * real + imag * imag);
            magnitude = log10(magnitude + 1.0f) * 140.0f;
            smoothed_spectrum[i] = smoothed_spectrum[i] * config.smoothingFactor + magnitude * (1.0f - config.smoothingFactor);
            if (i < 10) bassEnergy += smoothed_spectrum[i];
            totalEnergy += smoothed_spectrum[i];
        }
        bassEnergy /= 10.0f;
        totalEnergy /= NUM_BINS;

        globalRotation += (config.rotationSpeed * dt) * (1.0f + bassEnergy * 0.02f);
        if (globalRotation > 2.0f * 3.14159265358979323846f) globalRotation -= 2.0f * 3.14159265358979323846f;

        int currentWidth = GetScreenWidth();
        int currentHeight = GetScreenHeight();
        Vector2 renderCenter = { (float)currentWidth / 2, (float)currentHeight / 2 };

        float pulseScale = 1.0f + (totalEnergy * 0.002f);

        if (config.enableBassShake && bassEnergy > config.shakeThreshold) {
            float intensity = (bassEnergy - config.shakeThreshold) / 50.0f;
            if (intensity > 1.0f) intensity = 1.0f;
            renderCenter.x += GetRandomFloat(-config.maxShakeOffset, config.maxShakeOffset) * intensity;
            renderCenter.y += GetRandomFloat(-config.maxShakeOffset, config.maxShakeOffset) * intensity;
        }

        float flashFactor = 0.0f;
        if (config.enableBassFlash && bassEnergy > config.shakeThreshold * 0.5f) {
            flashFactor = (bassEnergy - config.shakeThreshold * 0.5f) / (config.shakeThreshold);
            if (flashFactor > 1.0f) flashFactor = 1.0f;
            flashFactor *= config.flashIntensity;
        }

        if (config.enableParticles && bassEnergy > config.shakeThreshold * 0.7f) {
            int spawnCount = (int)(bassEnergy / 30.0f);
            for (int i = 0; i < spawnCount && particles.size() < (size_t)config.maxParticles; i++) {
                float angle = GetRandomFloat(0.0f, 2.0f * 3.14159265358979323846f);
                float speed = GetRandomFloat(config.particleSpeed * 0.5f, config.particleSpeed * 1.5f);

                Particle p;
                p.position = {
                    renderCenter.x + cos(angle) * (config.baseRadius * pulseScale),
                    renderCenter.y + sin(angle) * (config.baseRadius * pulseScale)
                };
                p.velocity = { cos(angle) * speed, sin(angle) * speed };
                p.maxLife = GetRandomFloat(0.5f, 1.2f);
                p.life = p.maxLife;
                p.size = GetRandomFloat(2.0f, 5.0f);
                p.color = GetThemeColor((int)config.colorTheme, globalHueOffset, GetRandomFloat(0.0f, 1.0f), 0.0f);

                particles.push_back(p);
            }
        }

        for (auto& p : particles) {
            p.position.x += p.velocity.x * dt;
            p.position.y += p.velocity.y * dt;
            p.life -= dt;
            p.color.a = (unsigned char)(255.0f * (p.life / p.maxLife));
        }

        particles.erase(std::remove_if(particles.begin(), particles.end(),
            [](const Particle& p) { return p.life <= 0.0f; }), particles.end());

        BeginDrawing();

        Color actualBgColor = config.bgColor;
        if (flashFactor > 0.0f) {
            Color flashColor = GetThemeColor((int)config.colorTheme, globalHueOffset, 0.5f, 0.0f);
            actualBgColor.r = (unsigned char)(config.bgColor.r + (flashColor.r - config.bgColor.r) * flashFactor);
            actualBgColor.g = (unsigned char)(config.bgColor.g + (flashColor.g - config.bgColor.g) * flashFactor);
            actualBgColor.b = (unsigned char)(config.bgColor.b + (flashColor.b - config.bgColor.b) * flashFactor);
        }

        if (forceClear || !config.enableTrails) {
            ClearBackground(actualBgColor);
        }
        else {
            Color trailColor = actualBgColor;
            trailColor.a = (unsigned char)(config.trailAlpha * 255.0f);
            DrawRectangle(0, 0, currentWidth, currentHeight, trailColor);
        }

        for (const auto& p : particles) {
            DrawCircleV(p.position, p.size * (p.life / p.maxLife), p.color);
        }

        float dynamicRadius = (config.baseRadius + (totalEnergy * 0.4f)) * pulseScale;

        DrawCircleV(renderCenter, dynamicRadius - 2.0f, Fade(config.bgColor, 0.9f));

        if (hasImage) {
            float imgScale = (dynamicRadius * 1.8f * config.imageScale) / 512.0f;
            Rectangle source = { 0.0f, 0.0f, 512.0f, 512.0f };
            Rectangle dest = { renderCenter.x, renderCenter.y, 512.0f * imgScale, 512.0f * imgScale };
            Vector2 origin = { dest.width / 2.0f, dest.height / 2.0f };
            DrawTexturePro(centerImage, source, dest, origin, 0.0f, WHITE);
        }
        else {
            int fontSize = (int)(dynamicRadius * 0.35f);
            Vector2 textSize = MeasureTextEx(GetFontDefault(), config.centerText, fontSize, 2);
            DrawTextEx(GetFontDefault(), config.centerText, { renderCenter.x - textSize.x / 2, renderCenter.y - textSize.y / 2 }, fontSize, 2, LIGHTGRAY);
        }

        int symCount = (int)config.symmetry;
        if (symCount % 2 != 0) symCount++;
        float sliceAngle = (2.0f * 3.14159265358979323846f) / symCount;

        for (int s = 0; s < symCount; s++) {
            float startAngleOffset = s * sliceAngle + globalRotation;

            for (int i = 0; i < NUM_BINS; i++) {
                float fraction = (float)i / NUM_BINS;
                float localAngle = fraction * sliceAngle;

                if (s % 2 == 1) localAngle = sliceAngle - localAngle;

                float finalAngle = startAngleOffset + localAngle - 3.14159265358979323846f / 2.0f;

                float lineLength = smoothed_spectrum[i] * 1.8f * pulseScale;
                if (lineLength > config.maxLineLength) lineLength = config.maxLineLength;

                Color lineColor = GetThemeColor((int)config.colorTheme, globalHueOffset, fraction, lineLength);

                Vector2 startPos = {
                    renderCenter.x + cos(finalAngle) * dynamicRadius,
                    renderCenter.y + sin(finalAngle) * dynamicRadius
                };
                Vector2 endPos = {
                    renderCenter.x + cos(finalAngle) * (dynamicRadius + lineLength),
                    renderCenter.y + sin(finalAngle) * (dynamicRadius + lineLength)
                };

                DrawLineEx(startPos, endPos, config.lineThickness, lineColor);
            }
        }

        if (GuiButton(Rectangle{ (float)currentWidth - 50, (float)currentHeight - 50, 35, 35 }, GuiIconText(ICON_GEAR, ""))) {
            showSettings = !showSettings;
        }

        if (showSettings) {
            float panelWidth = 340;
            float panelHeight = 840;
            float panelX = currentWidth - panelWidth - 20;
            float panelY = currentHeight - panelHeight - 60;
            if (panelY < 10) panelY = 10;

            DrawRectangle(panelX, panelY, panelWidth, panelHeight, Fade(BLACK, 0.95f));
            DrawRectangleLines(panelX, panelY, panelWidth, panelHeight, Fade(WHITE, 0.4f));

            float curY = panelY + 15;
            float padding = 26;
            float startX = panelX + 15;
            float sliderW = panelWidth - 110;

            GuiLabel(Rectangle{ startX, curY, 200, 20 }, "PRO VISUALIZER SETTINGS");
            curY += padding + 5;

            GuiLabel(Rectangle{ startX, curY, 80, 20 }, "Text:");
            if (GuiTextBox(Rectangle{ startX + 40, curY, sliderW + 30, 20 }, config.centerText, 128, textEditMode)) {
                textEditMode = !textEditMode;
            }
            curY += padding;

            GuiLabel(Rectangle{ startX, curY, sliderW, 20 }, "(Drag & Drop .png/.jpg file into window)");
            curY += 20;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Img Scale", NULL, &config.imageScale, 0.2f, 3.0f);
            curY += 20;
            if (GuiButton(Rectangle{ startX, curY, sliderW + 65, 20 }, "CLEAR IMAGE (BACK TO TEXT)")) {
                config.imagePath[0] = '\0';
                if (hasImage) { UnloadTexture(centerImage); hasImage = false; }
            }
            curY += padding + 5;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Theme 0-3", NULL, &config.colorTheme, 0.0f, 3.0f);
            curY += padding;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Symmetry", NULL, &config.symmetry, 2.0f, 12.0f);
            curY += padding;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Rotate Spd", NULL, &config.rotationSpeed, -3.0f, 3.0f);
            curY += padding;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Radius", NULL, &config.baseRadius, 50.0f, 400.0f);
            curY += padding;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Thickness", NULL, &config.lineThickness, 1.0f, 15.0f);
            curY += padding;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Length", NULL, &config.maxLineLength, 100.0f, 800.0f);
            curY += padding;

            GuiCheckBox(Rectangle{ startX, curY, 15, 15 }, " Motion Trails", &config.enableTrails);
            curY += padding - 5;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Trail Alpha", NULL, &config.trailAlpha, 0.05f, 1.0f);
            curY += padding;

            GuiCheckBox(Rectangle{ startX, curY, 15, 15 }, " Particles", &config.enableParticles);
            curY += padding - 5;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "P-Speed", NULL, &config.particleSpeed, 50.0f, 800.0f);
            curY += padding;

            GuiCheckBox(Rectangle{ startX, curY, 15, 15 }, " Bass Shake", &config.enableBassShake);
            curY += padding - 5;
            GuiCheckBox(Rectangle{ startX + 160, curY, 15, 15 }, " Bass Flash", &config.enableBassFlash);
            curY += padding - 5;

            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Shake Thr", NULL, &config.shakeThreshold, 50.0f, 300.0f);
            curY += padding;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "Flash Int", NULL, &config.flashIntensity, 0.1f, 1.0f);
            curY += padding + 5;

            GuiLabel(Rectangle{ startX, curY, 200, 15 }, "Background Color:");
            curY += 20;
            float bgR = config.bgColor.r, bgG = config.bgColor.g, bgB = config.bgColor.b;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "R", NULL, &bgR, 0, 255); curY += 18;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "G", NULL, &bgG, 0, 255); curY += 18;
            GuiSliderBar(Rectangle{ startX, curY, sliderW, 15 }, "B", NULL, &bgB, 0, 255);
            config.bgColor.r = (unsigned char)bgR; config.bgColor.g = (unsigned char)bgG; config.bgColor.b = (unsigned char)bgB;

            curY += 25;
            if (GuiButton(Rectangle{ startX, curY, sliderW / 2 - 5, 25 }, "SAVE CONFIG")) {
                SaveConfig(config);
            }
            if (GuiButton(Rectangle{ startX + sliderW / 2 + 5, curY, sliderW / 2 + 65, 25 }, "RESET ALL")) {
                config = VisualizerConfig();
                if (hasImage) { UnloadTexture(centerImage); hasImage = false; }
                SaveConfig(config);
            }
        }

        EndDrawing();
    }

    if (hasImage) UnloadTexture(centerImage);
    ma_device_uninit(&device);
    fftw_destroy_plan(plan);
    fftw_free(fft_in);
    fftw_free(fft_out);
    CloseWindow();

    return 0;
}