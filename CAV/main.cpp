// iRONLIM and small Ai project. 
#include <iostream>
#include <vector>
#include <cmath>
#include <mutex>
#include <cstdlib>
#include <algorithm>
#include <fstream> 
#include <string>
#include <memory>
#include <thread>
#include <atomic>

#pragma comment(lib, "windowsapp")
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#if defined(_MSC_VER)
#define _CRT_SECURE_NO_WARNINGS
#pragma warning(disable: 4244 4305 4018 4996)
#pragma warning(push, 0)
#pragma comment(linker, "/SUBSYSTEM:windows /ENTRY:mainCRTStartup")
#endif

#if defined(_WIN32) || defined(_WIN64)
#define NOGDI
#define NOUSER
#define NOMINMAX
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

#include "raylib.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include "fftw3.h"

#undef PI

namespace Constants {
    constexpr int FFT_SIZE = 2048;
    constexpr int NUM_BINS = 256;
    constexpr float PI = 3.1415926535f;
}

const char* glitchFragShader = R"(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
out vec4 finalColor;
uniform sampler2D texture0;
uniform float glitchPower;

void main() {
    vec2 uv = fragTexCoord;
    float offset = glitchPower * 0.08;
    float r = texture(texture0, vec2(uv.x + offset, uv.y)).r;
    float g = texture(texture0, uv).g;
    float b = texture(texture0, vec2(uv.x - offset, uv.y)).b;
    finalColor = vec4(r, g, b, 1.0);
}
)";

struct FkVisualizerConfig {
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
    bool enableSpotify = false;

    bool enableGlitch = false;
    float glitchIntensity = 0.8f;
    bool enableMousePhysics = false;

    static std::string Save(const std::string& s) {
        if (s.empty()) return "EMPTY_VAL";
        std::string res = s;
        for (char& c : res) if (c == ' ') c = '_';
        return res;
    }

    static void Load(const std::string& s, char* dest) {
        if (s == "EMPTY_VAL") { dest[0] = '\0'; return; }
        std::string res = s;
        for (char& c : res) if (c == '_') c = ' ';
        TextCopy(dest, res.c_str());
    }
};

struct Particle {
    Vector2 position;
    Vector2 velocity;
    float life;
    float maxLife;
    Color color;
    float size;
};

struct SpotifyStuffBoys {
    char songName[256] = "Waiting for Music...";
    char artistName[256] = "IronLim Media Catcher";
    float progress = 0.0f;
    bool isPlaying = false;
    Texture2D albumArt = { 0 };
    std::vector<unsigned char> rawImageBytes;
    bool hasNewArt = false;
    std::string currentThumbId = "";
    std::mutex mtx;
};

class AudioFucker {
public:
    AudioFucker() {
        fft_in = (double*)fftw_malloc(sizeof(double) * Constants::FFT_SIZE);
        fft_out = (fftw_complex*)fftw_malloc(sizeof(fftw_complex) * Constants::FFT_SIZE);
        plan = fftw_plan_dft_r2c_1d(Constants::FFT_SIZE, fft_in, fft_out, FFTW_ESTIMATE);

        input_buffer.assign(Constants::FFT_SIZE, 0.0);
    }

    ~AudioFucker() {
        if (plan) fftw_destroy_plan(plan);
        fftw_free(fft_in);
        fftw_free(fft_out);
    }

    static void DataPlsCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
        auto* processor = static_cast<AudioFucker*>(pDevice->pUserData);
        if (!pInput || !processor) return;

        const float* pSamples = (const float*)pInput;
        int channels = pDevice->capture.channels;

        std::lock_guard<std::mutex> lock(processor->buffer_mutex);

        int frames_to_copy = std::min((int)frameCount, Constants::FFT_SIZE);

        for (int i = 0; i < Constants::FFT_SIZE - frames_to_copy; ++i) {
            processor->input_buffer[i] = processor->input_buffer[i + frames_to_copy];
        }

        for (int i = 0; i < frames_to_copy; ++i) {
            float sample = 0;
            for (int c = 0; c < channels; ++c) sample += pSamples[i * channels + c];
            processor->input_buffer[(Constants::FFT_SIZE - frames_to_copy) + i] = (double)(sample / channels);
        }
    }

    void DoingFFT(std::vector<float>& smoothed, float smoothing) {
        {
            std::lock_guard<std::mutex> lock(buffer_mutex);
            for (int i = 0; i < Constants::FFT_SIZE; ++i) {
                double multiplier = 0.5 * (1.0 - cos(2.0 * Constants::PI * i / (Constants::FFT_SIZE - 1)));
                fft_in[i] = input_buffer[i] * multiplier;
            }
        }

        fftw_execute(plan);

        for (int i = 0; i < Constants::NUM_BINS; ++i) {
            double real = fft_out[i][0];
            double imag = fft_out[i][1];
            float magnitude = (float)sqrt(real * real + imag * imag);
            magnitude = log10(magnitude + 1.0f) * 140.0f;

            smoothed[i] = smoothed[i] * smoothing + magnitude * (1.0f - smoothing);
        }
    }

private:
    double* fft_in;
    fftw_complex* fft_out;
    fftw_plan plan;
    std::vector<double> input_buffer;
    std::mutex buffer_mutex;
};

class SpotifyFucker {
public:
    SpotifyFucker(SpotifyStuffBoys& sharedData) : data(sharedData), running(true) {
        worker = std::thread(&SpotifyFucker::StealDataLoop, this);
    }

    ~SpotifyFucker() {
        running = false;
        if (worker.joinable()) worker.join();
    }

private:
    SpotifyStuffBoys& data;
    std::atomic<bool> running;
    std::thread worker;

    void StealDataLoop() {
        winrt::init_apartment();

        while (running) {
            try {
                using namespace winrt::Windows::Media::Control;
                auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                auto session = manager.GetCurrentSession();

                if (session) {
                    auto props = session.TryGetMediaPropertiesAsync().get();
                    auto timeline = session.GetTimelineProperties();

                    std::string titleStr = winrt::to_string(props.Title());
                    std::string artistStr = winrt::to_string(props.Artist());
                    float prog = 0.0f;

                    if (timeline.EndTime().count() > 0) {
                        prog = (float)timeline.Position().count() / (float)timeline.EndTime().count();
                    }

                    {
                        std::lock_guard<std::mutex> lock(data.mtx);
                        TextCopy(data.songName, titleStr.empty() ? "Unknown Track" : titleStr.c_str());
                        TextCopy(data.artistName, artistStr.empty() ? "Unknown Artist" : artistStr.c_str());
                        data.progress = prog;
                        data.isPlaying = true;
                    }

                    if (data.currentThumbId != titleStr) {
                        auto thumbRef = props.Thumbnail();
                        if (thumbRef) {
                            auto stream = thumbRef.OpenReadAsync().get();
                            auto reader = winrt::Windows::Storage::Streams::DataReader(stream);
                            reader.LoadAsync((uint32_t)stream.Size()).get();

                            std::vector<unsigned char> tempBytes(stream.Size());
                            reader.ReadBytes(tempBytes);

                            std::lock_guard<std::mutex> lock(data.mtx);
                            data.rawImageBytes = std::move(tempBytes);
                            data.hasNewArt = true;
                            data.currentThumbId = titleStr;
                        }
                    }
                }
                else {
                    std::lock_guard<std::mutex> lock(data.mtx);
                    data.isPlaying = false;
                }
            }
            catch (...) {}

            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }
};

class Visualizerdotexe {
public:
    Visualizerdotexe() : screenWidth(1280), screenHeight(720) {
        Loadthecfg();
        InitWindow(screenWidth, screenHeight, "Make by ironlim");
        SetTargetFPS(60);
        SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);

        GuiLoadStyleDefault();
        GuiSetStyle(DEFAULT, TEXT_SIZE, 15);

        Loadtheimg();
        AudioPowerGaoGao();

        renderTarget = LoadRenderTexture(screenWidth, screenHeight);
        fxShader = LoadShaderFromMemory(0, glitchFragShader);
        glitchPowerLoc = GetShaderLocation(fxShader, "glitchPower");

        smoothed_spectrum.assign(Constants::NUM_BINS, 0.0f);
        mediaCatcher = std::make_unique<SpotifyFucker>(currentTrack);
    }

    ~Visualizerdotexe() {
        if (hasImage) UnloadTexture(centerImage);
        if (currentTrack.albumArt.id != 0) UnloadTexture(currentTrack.albumArt);
        UnloadRenderTexture(renderTarget);
        UnloadShader(fxShader);
        mediaCatcher.reset();
        ma_device_uninit(&device);
        CloseWindow();
    }

    void Run() {
        while (!WindowShouldClose()) {
            loo();
            Draw();
        }
    }

private:
    int screenWidth, screenHeight;
    FkVisualizerConfig config;
    AudioFucker audio_proc;
    ma_device device;

    SpotifyStuffBoys currentTrack;
    std::unique_ptr<SpotifyFucker> mediaCatcher;

    Texture2D centerImage = { 0 };
    bool hasImage = false;
    bool showSettings = false;
    bool textEditMode = false;
    bool forceClear = false;

    RenderTexture2D renderTarget;
    Shader fxShader;
    int glitchPowerLoc;

    std::vector<float> smoothed_spectrum;
    std::vector<Particle> particles;
    float globalHueOffset = 0.0f;
    float globalRotation = 0.0f;
    float currentGlitchPower = 0.0f;

    void Loadthecfg() {
        std::ifstream in("config.ini");
        if (!in.is_open()) return;

        int r, g, b, spot, glch, phys;
        std::string txtStr, imgStr;

        if (!(in >> config.baseRadius >> config.maxLineLength >> config.lineThickness
            >> config.smoothingFactor >> config.rotationSpeed >> config.symmetry
            >> config.colorTheme >> config.enableTrails >> config.trailAlpha
            >> config.enableParticles >> config.maxParticles >> config.particleSpeed
            >> config.enableBassShake >> config.shakeThreshold >> config.maxShakeOffset
            >> config.enableBassFlash >> config.flashIntensity
            >> r >> g >> b >> config.imageScale >> txtStr >> imgStr)) return;

        config.bgColor = { (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
        FkVisualizerConfig::Load(txtStr, config.centerText);
        FkVisualizerConfig::Load(imgStr, config.imagePath);

        if (in >> spot) config.enableSpotify = (spot != 0);
        if (in >> glch) config.enableGlitch = (glch != 0);
        if (in >> config.glitchIntensity) {}
        if (in >> phys) config.enableMousePhysics = (phys != 0);
    }

    void Savethecfg() {
        std::ofstream out("config.ini");
        if (out.is_open()) {
            out << config.baseRadius << "\n" << config.maxLineLength << "\n" << config.lineThickness << "\n"
                << config.smoothingFactor << "\n" << config.rotationSpeed << "\n" << config.symmetry << "\n"
                << config.colorTheme << "\n" << config.enableTrails << "\n" << config.trailAlpha << "\n"
                << config.enableParticles << "\n" << config.maxParticles << "\n" << config.particleSpeed << "\n"
                << config.enableBassShake << "\n" << config.shakeThreshold << "\n" << config.maxShakeOffset << "\n"
                << config.enableBassFlash << "\n" << config.flashIntensity << "\n"
                << (int)config.bgColor.r << "\n" << (int)config.bgColor.g << "\n" << (int)config.bgColor.b << "\n"
                << config.imageScale << "\n"
                << FkVisualizerConfig::Save(config.centerText) << "\n"
                << FkVisualizerConfig::Save(config.imagePath) << "\n"
                << (config.enableSpotify ? 1 : 0) << "\n"
                << (config.enableGlitch ? 1 : 0) << "\n"
                << config.glitchIntensity << "\n"
                << (config.enableMousePhysics ? 1 : 0) << "\n";
        }
    }

    void AudioPowerGaoGao() {
        ma_device_config deviceConfig = ma_device_config_init(ma_device_type_loopback);
        deviceConfig.capture.format = ma_format_f32;
        deviceConfig.dataCallback = AudioFucker::DataPlsCallback;
        deviceConfig.pUserData = &audio_proc;

        if (ma_device_init(NULL, &deviceConfig, &device) != MA_SUCCESS) {}
        ma_device_start(&device);
    }

    void Loadtheimg() {
        if (config.imagePath[0] != '\0' && FileExists(config.imagePath)) {
            if (hasImage) UnloadTexture(centerImage);
            centerImage = InjectCircular(config.imagePath);
            hasImage = (centerImage.id != 0);
        }
    }

    void LoadSpotifyImgFromMemory(const std::vector<unsigned char>& data) {
        if (data.empty()) return;

        Image img = LoadImageFromMemory(".png", data.data(), (int)data.size());
        if (img.data == nullptr) {
            img = LoadImageFromMemory(".jpg", data.data(), (int)data.size());
        }

        if (img.data != nullptr) {
            int size = std::min(img.width, img.height);
            Rectangle cropRec = { (img.width - size) / 2.0f, (img.height - size) / 2.0f, (float)size, (float)size };
            ImageCrop(&img, cropRec);
            ImageResize(&img, 512, 512);
            ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);

            Image mask = GenImageColor(512, 512, BLANK);
            ImageDrawCircle(&mask, 256, 256, 256, WHITE);
            ImageAlphaMask(&img, mask);
            UnloadImage(mask);

            if (currentTrack.albumArt.id != 0) UnloadTexture(currentTrack.albumArt);
            currentTrack.albumArt = LoadTextureFromImage(img);
            SetTextureFilter(currentTrack.albumArt, TEXTURE_FILTER_BILINEAR);
            UnloadImage(img);
        }
    }

    Texture2D InjectCircular(const char* path) {
        Image img = LoadImage(path);
        if (img.data == nullptr) return { 0 };

        int size = std::min(img.width, img.height);
        Rectangle cropRec = { (img.width - size) / 2.0f, (img.height - size) / 2.0f, (float)size, (float)size };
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

    Color GetColorBoysed(float fraction, float intensity) {
        float h, s = 0.85f, v = 0.95f;
        int theme = (int)config.colorTheme;

        if (theme == 0) h = fmod(globalHueOffset + fraction * 180.0f + intensity * 0.1f, 360.0f);
        else if (theme == 1) {
            h = fmod(280.0f + fraction * 80.0f + intensity * 0.2f, 360.0f);
            if (h > 340.0f) h -= 160.0f;
            s = 0.9f; v = 1.0f;
        }
        else if (theme == 2) { h = fraction * 50.0f + intensity * 0.05f; s = 0.95f; v = 1.0f; }
        else { h = 180.0f + fraction * 60.0f + intensity * 0.05f; }

        if (h < 0.0f) h += 360.0f;
        return ColorFromHSV(h, s, v);
    }

    void HandOfFateTekanOnly() {
        forceClear = false;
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
            UnloadRenderTexture(renderTarget);
            renderTarget = LoadRenderTexture(screenWidth, screenHeight);
            forceClear = true;
        }

        if (IsFileDropped()) {
            FilePathList droppedFiles = LoadDroppedFiles();
            if (droppedFiles.count > 0) {
                const char* ext = GetFileExtension(droppedFiles.paths[0]);
                if (TextIsEqual(ext, ".png") || TextIsEqual(ext, ".jpg") || TextIsEqual(ext, ".jpeg")) {
                    TextCopy(config.imagePath, droppedFiles.paths[0]);
                    Loadtheimg();
                    config.enableSpotify = false;
                }
            }
            UnloadDroppedFiles(droppedFiles);
        }
    }

    void loo() {
        HandOfFateTekanOnly();
        float dt = GetFrameTime();

        std::vector<unsigned char> tempBytes;
        bool shouldUpdateArt = false;
        {
            std::lock_guard<std::mutex> lock(currentTrack.mtx);
            if (currentTrack.hasNewArt) {
                tempBytes = currentTrack.rawImageBytes;
                currentTrack.hasNewArt = false;
                shouldUpdateArt = true;
            }
        }
        if (shouldUpdateArt && !tempBytes.empty()) LoadSpotifyImgFromMemory(tempBytes);

        globalHueOffset = fmod(globalHueOffset + 30.0f * dt, 360.0f);
        audio_proc.DoingFFT(smoothed_spectrum, config.smoothingFactor);

        float bassEnergy = 0.0f;
        float totalEnergy = 0.0f;
        for (int i = 0; i < Constants::NUM_BINS; ++i) {
            if (i < 10) bassEnergy += smoothed_spectrum[i];
            totalEnergy += smoothed_spectrum[i];
        }
        bassEnergy /= 10.0f;
        totalEnergy /= Constants::NUM_BINS;

        globalRotation += (config.rotationSpeed * dt) * (1.0f + bassEnergy * 0.02f);

        if (config.enableParticles && bassEnergy > config.shakeThreshold * 0.7f) {
            int spawn = (int)(bassEnergy / 30.0f);
            for (int i = 0; i < spawn && particles.size() < (size_t)config.maxParticles; ++i) {
                float angle = (float)rand() / RAND_MAX * 2.0f * Constants::PI;
                float speed = config.particleSpeed * (0.5f + (float)rand() / RAND_MAX);

                particles.push_back({
                    { (float)screenWidth / 2, (float)screenHeight / 2 },
                    { cosf(angle) * speed, sinf(angle) * speed },
                    1.0f, 1.0f, GetColorBoysed(0.5f, 0), 3.0f
                    });
            }
        }

        Vector2 center = { (float)screenWidth / 2, (float)screenHeight / 2 };
        Vector2 mousePos = GetMousePosition();
        bool isClicking = IsMouseButtonDown(MOUSE_BUTTON_LEFT);

        for (auto it = particles.begin(); it != particles.end();) {
            if (config.enableMousePhysics) {
                Vector2 absPos = Vector2Add(center, it->position);
                float dx = mousePos.x - absPos.x;
                float dy = mousePos.y - absPos.y;
                float dist = sqrt(dx * dx + dy * dy);

                if (dist < 400.0f && dist > 1.0f) {
                    dx /= dist; dy /= dist;
                    if (isClicking) {
                        it->velocity.x -= dx * 3000.0f * dt;
                        it->velocity.y -= dy * 3000.0f * dt;
                    }
                    else {
                        it->velocity.x += (dx * 600.0f - dy * 300.0f) * dt;
                        it->velocity.y += (dy * 600.0f + dx * 300.0f) * dt;
                    }
                }
            }

            it->position.x += it->velocity.x * dt;
            it->position.y += it->velocity.y * dt;
            it->life -= dt;
            if (it->life <= 0) it = particles.erase(it);
            else ++it;
        }

        if (config.enableGlitch && bassEnergy > config.shakeThreshold * 0.9f) {
            currentGlitchPower = config.glitchIntensity;
        }
        else {
            currentGlitchPower -= 2.0f * dt;
            if (currentGlitchPower < 0.0f) currentGlitchPower = 0.0f;
        }
    }

    void Draw() {
        BeginTextureMode(renderTarget);

        float bassEnergy = 0.0f;
        for (int i = 0; i < 10; i++) bassEnergy += smoothed_spectrum[i];
        bassEnergy /= 10.0f;

        float totalEnergy = 0.0f;
        for (float f : smoothed_spectrum) totalEnergy += f;
        totalEnergy /= Constants::NUM_BINS;

        Vector2 center = { (float)screenWidth / 2, (float)screenHeight / 2 };
        float pulse = 1.0f + (totalEnergy * 0.002f);

        if (config.enableBassShake && bassEnergy > config.shakeThreshold) {
            float intensity = std::min(1.0f, (bassEnergy - config.shakeThreshold) / 50.0f);
            center.x += ((float)rand() / RAND_MAX - 0.5f) * config.maxShakeOffset * 2.0f * intensity;
            center.y += ((float)rand() / RAND_MAX - 0.5f) * config.maxShakeOffset * 2.0f * intensity;
        }

        Color bg = config.bgColor;
        if (config.enableBassFlash && bassEnergy > config.shakeThreshold * 0.5f) {
            float f = std::min(1.0f, (bassEnergy - config.shakeThreshold * 0.5f) / config.shakeThreshold) * config.flashIntensity;
            Color flash = GetColorBoysed(0.5f, 0);
            bg.r += (flash.r - bg.r) * f; bg.g += (flash.g - bg.g) * f; bg.b += (flash.b - bg.b) * f;
        }

        if (forceClear || !config.enableTrails) ClearBackground(bg);
        else DrawRectangle(0, 0, screenWidth, screenHeight, Fade(bg, config.trailAlpha));

        for (const auto& p : particles) {
            DrawCircleV(Vector2Add(center, p.position), p.size * (p.life / p.maxLife), Fade(p.color, p.life / p.maxLife));
        }

        float dynRad = (config.baseRadius + (totalEnergy * 0.4f)) * pulse;

        DrawCircleV(center, dynRad - 2.0f, Fade(config.bgColor, 0.9f));

        if (config.enableSpotify) {
            char localSong[256], localArtist[256];
            float localProg = 0.0f;
            {
                std::lock_guard<std::mutex> lock(currentTrack.mtx);
                TextCopy(localSong, currentTrack.songName);
                TextCopy(localArtist, currentTrack.artistName);
                localProg = currentTrack.progress;
            }

            if (currentTrack.albumArt.id != 0) {
                float scale = (dynRad * 1.8f * config.imageScale) / 512.0f;
                DrawTexturePro(currentTrack.albumArt, { 0,0,512,512 }, { center.x, center.y, 512 * scale, 512 * scale }, { 256 * scale, 256 * scale }, 0, WHITE);
            }

            int titleSize = 28;
            int artistSize = 18;
            Vector2 titleTs = MeasureTextEx(GetFontDefault(), localSong, titleSize, 2);
            Vector2 artistTs = MeasureTextEx(GetFontDefault(), localArtist, artistSize, 2);

            float topMargin = 30.0f;
            DrawTextEx(GetFontDefault(), localSong, { (float)screenWidth / 2 - titleTs.x / 2, topMargin }, titleSize, 2, WHITE);
            DrawTextEx(GetFontDefault(), localArtist, { (float)screenWidth / 2 - artistTs.x / 2, topMargin + titleSize + 5.0f }, artistSize, 2, LIGHTGRAY);

            float barWidth = 450.0f;
            float barHeight = 8.0f;
            float barYOffset = topMargin + titleSize + artistSize + 20.0f;

            Rectangle barBg = { (float)screenWidth / 2 - barWidth / 2, barYOffset, barWidth, barHeight };
            Rectangle barProgress = { (float)screenWidth / 2 - barWidth / 2, barYOffset, barWidth * localProg, barHeight };

            DrawRectangleRec(barBg, Fade(DARKGRAY, 0.6f));
            DrawRectangleRec(barProgress, GetColorBoysed(0.5f, bassEnergy));

        }
        else {
            if (hasImage) {
                float scale = (dynRad * 1.8f * config.imageScale) / 512.0f;
                DrawTexturePro(centerImage, { 0,0,512,512 }, { center.x, center.y, 512 * scale, 512 * scale }, { 256 * scale, 256 * scale }, 0, WHITE);
            }
            else {
                int fs = (int)(dynRad * 0.35f);
                Vector2 ts = MeasureTextEx(GetFontDefault(), config.centerText, fs, 2);
                DrawTextEx(GetFontDefault(), config.centerText, { center.x - ts.x / 2, center.y - ts.y / 2 }, fs, 2, LIGHTGRAY);
            }
        }

        int sym = (int)config.symmetry; if (sym % 2 != 0) sym++;
        float slice = (2.0f * Constants::PI) / sym;
        for (int s = 0; s < sym; s++) {
            float startAngle = s * slice + globalRotation;
            for (int i = 0; i < Constants::NUM_BINS; i++) {
                float f = (float)i / Constants::NUM_BINS;
                float local = (s % 2 == 1) ? (slice - f * slice) : (f * slice);
                float angle = startAngle + local - Constants::PI / 2.0f;
                float len = std::min(config.maxLineLength, smoothed_spectrum[i] * 1.8f * pulse);

                Vector2 p1 = { center.x + cosf(angle) * dynRad, center.y + sinf(angle) * dynRad };
                Vector2 p2 = { center.x + cosf(angle) * (dynRad + len), center.y + sinf(angle) * (dynRad + len) };
                DrawLineEx(p1, p2, config.lineThickness, GetColorBoysed(f, len));
            }
        }

        EndTextureMode();

        BeginDrawing();
        ClearBackground(BLACK);

        if (config.enableGlitch && currentGlitchPower > 0.0f) {
            SetShaderValue(fxShader, glitchPowerLoc, &currentGlitchPower, SHADER_UNIFORM_FLOAT);
            BeginShaderMode(fxShader);
        }

        DrawTextureRec(renderTarget.texture, { 0, 0, (float)renderTarget.texture.width, (float)-renderTarget.texture.height }, { 0, 0 }, WHITE);

        if (config.enableGlitch && currentGlitchPower > 0.0f) {
            EndShaderMode();
        }

        DrawUI();
        EndDrawing();
    }

    void DrawUI() {
        if (GuiButton({ (float)screenWidth - 50, (float)screenHeight - 50, 35, 35 }, GuiIconText(ICON_GEAR, ""))) showSettings = !showSettings;
        if (!showSettings) return;

        float pW = 340, pH = 920;
        float pX = screenWidth - pW - 20, pY = std::max(10.0f, screenHeight - pH - 60.0f);
        DrawRectangle(pX, pY, pW, pH, Fade(BLACK, 0.9f));

        float y = pY + 15, x = pX + 15, sW = pW - 110;
        GuiLabel({ x, y, 200, 20 }, "SETTINGS"); y += 30;
        if (GuiTextBox({ x + 40, y, sW + 30, 20 }, config.centerText, 128, textEditMode)) textEditMode = !textEditMode; y += 26;
        GuiLabel({ x, y, sW, 20 }, "(Drag & Drop .png/.jpg file)"); y += 20;
        GuiSliderBar({ x, y, sW, 15 }, "Img Scale", NULL, &config.imageScale, 0.2f, 3.0f); y += 20;
        if (GuiButton({ x, y, sW + 65, 20 }, "CLEAR IMAGE")) { config.imagePath[0] = '\0'; hasImage = false; } y += 30;

        GuiCheckBox({ x, y, 15, 15 }, " Enable Spotify Sync", &config.enableSpotify); y += 26;
        GuiCheckBox({ x, y, 15, 15 }, " Mouse Physics", &config.enableMousePhysics); y += 26;

        GuiCheckBox({ x, y, 15, 15 }, " Glitch FX", &config.enableGlitch);
        GuiSliderBar({ x + 100, y, sW - 100, 15 }, "Power", NULL, &config.glitchIntensity, 0.1f, 2.0f); y += 30;

        GuiSliderBar({ x, y, sW, 15 }, "Theme", NULL, &config.colorTheme, 0.0f, 3.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Symmetry", NULL, &config.symmetry, 2.0f, 12.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Rotate", NULL, &config.rotationSpeed, -3.0f, 3.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Radius", NULL, &config.baseRadius, 50.0f, 400.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Thickness", NULL, &config.lineThickness, 1.0f, 15.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Length", NULL, &config.maxLineLength, 100.0f, 800.0f); y += 26;

        GuiCheckBox({ x, y, 15, 15 }, " Trails", &config.enableTrails); y += 21;
        GuiSliderBar({ x, y, sW, 15 }, "Alpha", NULL, &config.trailAlpha, 0.05f, 1.0f); y += 26;
        GuiCheckBox({ x, y, 15, 15 }, " Particles", &config.enableParticles); y += 21;
        GuiSliderBar({ x, y, sW, 15 }, "P-Speed", NULL, &config.particleSpeed, 50.0f, 800.0f); y += 26;

        GuiCheckBox({ x, y, 15, 15 }, " Shake", &config.enableBassShake);
        GuiCheckBox({ x + 160, y, 15, 15 }, " Flash", &config.enableBassFlash); y += 21;
        GuiSliderBar({ x, y, sW, 15 }, "Thr", NULL, &config.shakeThreshold, 50.0f, 300.0f); y += 26;
        GuiSliderBar({ x, y, sW, 15 }, "Flash Int", NULL, &config.flashIntensity, 0.1f, 1.0f); y += 31;

        float r = config.bgColor.r, g = config.bgColor.g, b = config.bgColor.b;
        GuiSliderBar({ x, y, sW, 15 }, "R", NULL, &r, 0, 255); y += 18;
        GuiSliderBar({ x, y, sW, 15 }, "G", NULL, &g, 0, 255); y += 18;
        GuiSliderBar({ x, y, sW, 15 }, "B", NULL, &b, 0, 255); y += 25;
        config.bgColor = { (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };

        if (GuiButton({ x, y, sW / 2 - 5, 25 }, "SAVE")) Savethecfg();
        if (GuiButton({ x + sW / 2 + 5, y, sW / 2 + 65, 25 }, "RESET")) { config = FkVisualizerConfig(); hasImage = false; Savethecfg(); }
    }

    Vector2 Vector2Add(Vector2 v1, Vector2 v2) { return { v1.x + v2.x, v1.y + v2.y }; }
};

int main() {
    Visualizerdotexe app;
    app.Run();
    return 0;
}
