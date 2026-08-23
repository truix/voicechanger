#pragma once
#include "audio/audio_engine.h"
#include "voice/rvc_engine.h"
#include "voice/pipeline.h"
#include <string>

class App {
public:
    bool init();
    void shutdown();
    void draw();   // call once per frame inside the fullscreen host window

private:
    enum class Page { Home, Devices, Models, Settings };

    void drawSidebar(float width, float height);
    void drawHome();
    void drawDevices();
    void drawModels();
    void drawSettings();
    void switchPage(Page p);

    void toggleConvert();
    void startAudio();
    void loadConfig();
    void saveConfig();
    void installVbCable();   // download official pack + launch its installer
    std::wstring openFileDialog(const wchar_t* filter);

    // 0 idle, 1 downloading, 2 installer running, 3 finished (refresh pending), -1 failed
    std::atomic<int> cableInstall_{0};

    audio::AudioEngine engine_;
    voice::RvcEngine   rvc_;
    voice::Pipeline    pipeline_{engine_, rvc_};

    Page page_ = Page::Home;
    int  captureIdx_ = -1;
    int  playbackIdx_ = -1;
    bool converting_ = false;

    std::wstring encoderPath_, modelPath_, rmvpePath_;
    std::string  capName_, playName_;   // persisted device selections
    void loadModelAndIndex(const std::wstring& path);   // model + matching .feat
    std::string  toast_;
    double       toastUntil_ = 0.0;
    void showToast(const std::string& msg);
};
