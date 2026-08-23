#include "app.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "ui/anim.h"
#include "imgui.h"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <urlmon.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace theme;
namespace fs = std::filesystem;

// ---------- config ----------

static fs::path configPath() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(buf).parent_path() / L"verdantvoice.ini";
}

static std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

void App::loadConfig() {
    std::ifstream f(configPath());
    if (!f) return;
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if      (k == "encoder")   encoderPath_ = widen(v);
        else if (k == "model")     modelPath_ = widen(v);
        else if (k == "pitch")     rvc_.pitchSemitones = atoi(v.c_str());
        else if (k == "model_sr")  rvc_.modelSampleRate = atoi(v.c_str());
        else if (k == "chunk_ms")  pipeline_.chunkMs = atoi(v.c_str());
        else if (k == "gain")      engine_.outputGain = (float)atof(v.c_str());
        else if (k == "gpu")       rvc_.useGpu = (v == "1");
        else if (k == "rmvpe")     rmvpePath_ = widen(v);
        else if (k == "index_rate") rvc_.indexRate = (float)atof(v.c_str());
        else if (k == "capture")   capName_ = v;
        else if (k == "playback")  playName_ = v;
    }
}

void App::saveConfig() {
    std::ofstream f(configPath());
    f << "encoder=" << narrow(encoderPath_) << "\n";
    f << "model="   << narrow(modelPath_) << "\n";
    f << "pitch="   << rvc_.pitchSemitones << "\n";
    f << "model_sr="<< rvc_.modelSampleRate << "\n";
    f << "chunk_ms="<< pipeline_.chunkMs.load() << "\n";
    f << "gain="    << engine_.outputGain << "\n";
    f << "gpu="     << (rvc_.useGpu ? 1 : 0) << "\n";
    f << "rmvpe="   << narrow(rmvpePath_) << "\n";
    f << "index_rate=" << rvc_.indexRate << "\n";
    if (captureIdx_ >= 0 && captureIdx_ < (int)engine_.captureDevices().size())
        f << "capture=" << engine_.captureDevices()[captureIdx_].name << "\n";
    if (playbackIdx_ >= 0 && playbackIdx_ < (int)engine_.playbackDevices().size())
        f << "playback=" << engine_.playbackDevices()[playbackIdx_].name << "\n";
}

// ---------- lifecycle ----------

bool App::init() {
    if (!engine_.init()) return false;
    loadConfig();
    // re-resolve persisted device names to current indices
    for (int i = 0; i < (int)engine_.captureDevices().size(); i++)
        if (!capName_.empty() && engine_.captureDevices()[i].name == capName_) captureIdx_ = i;
    for (int i = 0; i < (int)engine_.playbackDevices().size(); i++)
        if (!playName_.empty() && engine_.playbackDevices()[i].name == playName_) playbackIdx_ = i;
    // RMVPE lives next to the models; default to <modeldir>\rmvpe.onnx
    if (rmvpePath_.empty() || !fs::exists(rmvpePath_)) {
        fs::path base = !modelPath_.empty() ? fs::path(modelPath_).parent_path()
                      : !encoderPath_.empty() ? fs::path(encoderPath_).parent_path()
                      : configPath().parent_path() / "models";
        rmvpePath_ = (base / "rmvpe.onnx").wstring();
    }
    if (!encoderPath_.empty() && fs::exists(encoderPath_)) rvc_.loadEncoder(encoderPath_);
    if (fs::exists(rmvpePath_)) rvc_.loadRmvpe(rmvpePath_);
    if (!modelPath_.empty() && fs::exists(modelPath_))     loadModelAndIndex(modelPath_);
    if (rvc_.ready()) rvc_.warmup();   // compile DirectML kernels up front
    pipeline_.start();
    return true;
}

void App::loadModelAndIndex(const std::wstring& path) {
    if (!rvc_.loadModel(path)) { showToast(rvc_.lastError()); return; }
    modelPath_ = path;
    // matching feature index: same directory + basename + .feat
    fs::path feat = fs::path(path); feat.replace_extension(".feat");
    rvc_.clearIndex();
    if (fs::exists(feat)) {
        if (rvc_.loadIndex(feat.wstring())) showToast("Model + index loaded");
        else showToast("Model loaded (index failed: " + rvc_.lastError() + ")");
    } else {
        showToast("Model loaded (no .feat index found — weaker conversion)");
    }
    if (rvc_.ready()) rvc_.warmup();
}

void App::shutdown() {
    saveConfig();
    pipeline_.stop();
    engine_.shutdown();
}

void App::showToast(const std::string& msg) {
    toast_ = msg;
    toastUntil_ = ImGui::GetTime() + 3.5;
}

std::wstring App::openFileDialog(const wchar_t* filter) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) return file;
    return L"";
}

void App::installVbCable() {
    int expected = 0;
    if (!cableInstall_.compare_exchange_strong(expected, 1) && expected != -1) return;
    cableInstall_ = 1;

    std::thread([this] {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::wstring dir = std::wstring(tmp) + L"VerdantVoice_VBCable";
        CreateDirectoryW(dir.c_str(), nullptr);
        std::wstring zip = dir + L"\\VBCABLE_Driver_Pack.zip";

        // 1) download the official pack from vb-audio.com (never redistributed by us)
        HRESULT hr = URLDownloadToFileW(nullptr,
            L"https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack45.zip",
            zip.c_str(), 0, nullptr);
        if (FAILED(hr)) { cableInstall_ = -1; return; }

        // 2) extract
        std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "
                           L"\"Expand-Archive -Force '" + zip + L"' '" + dir + L"'\"";
        STARTUPINFOW si = { sizeof(si) };
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi = {};
        std::wstring cmdBuf = cmd;
        if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 120000);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }

        std::wstring setup = dir + L"\\VBCABLE_Setup_x64.exe";
        if (!fs::exists(setup)) { cableInstall_ = -1; return; }

        // 3) run VB-Audio's own installer elevated; user clicks "Install Driver"
        cableInstall_ = 2;
        SHELLEXECUTEINFOW sei = { sizeof(sei) };
        sei.fMask  = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas";
        sei.lpFile = setup.c_str();
        sei.nShow  = SW_SHOWNORMAL;
        if (ShellExecuteExW(&sei) && sei.hProcess) {
            WaitForSingleObject(sei.hProcess, INFINITE);
            CloseHandle(sei.hProcess);
            cableInstall_ = 3;
        } else {
            cableInstall_ = -1;  // user declined elevation or launch failed
        }
    }).detach();
}

void App::startAudio() {
    if (!engine_.start(captureIdx_, playbackIdx_)) {
        showToast(engine_.lastError());
        converting_ = false;
    }
}

void App::toggleConvert() {
    converting_ = !converting_;
    if (converting_) {
        if (!rvc_.ready()) {
            showToast("Load an encoder and a voice model first (Models page)");
            converting_ = false;
            return;
        }
        if (!engine_.running()) startAudio();
        engine_.setProcessing(true);
    } else {
        engine_.setProcessing(false);
    }
}

void App::switchPage(Page p) {
    if (page_ != p) {
        page_ = p;
        anim::ResetEntrances();
    }
}

// ---------- drawing ----------

void App::draw() {
    // VB-Cable installer just finished: rescan devices and route to the cable
    int done = 3;
    if (cableInstall_.compare_exchange_strong(done, 0)) {
        bool wasRunning = engine_.running();
        engine_.stop();
        engine_.refreshDevices();
        auto& devs = engine_.playbackDevices();
        for (int i = 0; i < (int)devs.size(); i++) {
            if (devs[i].name.find("CABLE Input") != std::string::npos) {
                playbackIdx_ = i;
                break;
            }
        }
        if (wasRunning) startAudio();
        saveConfig();
        showToast("Virtual cable installed — output routed to CABLE Input");
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    const float sidebarW = 224.0f;

    drawSidebar(sidebarW, avail.y);
    ImGui::SameLine(0, 0);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28, 26));
    ImGui::BeginChild("content", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (page_) {
        case Page::Home:     drawHome(); break;
        case Page::Devices:  drawDevices(); break;
        case Page::Models:   drawModels(); break;
        case Page::Settings: drawSettings(); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // toast
    if (!toast_.empty() && ImGui::GetTime() < toastUntil_) {
        float t = (float)(toastUntil_ - ImGui::GetTime());
        float a = ImClamp(t / 0.4f, 0.0f, 1.0f);
        ImVec2 vp = ImGui::GetMainViewport()->Size;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImGui::PushFont(g_fonts.semibold);
        ImVec2 sz = ImGui::CalcTextSize(toast_.c_str());
        ImGui::PopFont();
        ImVec2 pad(18, 12);
        ImVec2 boxSz(sz.x + pad.x * 2, sz.y + pad.y * 2);
        ImVec2 pos(vp.x * 0.5f - boxSz.x * 0.5f, vp.y - boxSz.y - 26.0f);
        dl->AddRectFilled(pos, ImVec2(pos.x + boxSz.x, pos.y + boxSz.y), IM_COL32(15, 37, 23, (int)(235 * a)), 12.0f);
        dl->AddText(g_fonts.semibold, g_fonts.semibold->LegacySize, ImVec2(pos.x + pad.x, pos.y + pad.y), IM_COL32(255, 255, 255, (int)(255 * a)), toast_.c_str());
    }
}

void App::drawSidebar(float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, White);
    ImGui::BeginChild("sidebar", ImVec2(width, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);

    // separator line on the right edge
    ImVec2 wp = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(wp.x + width - 1, wp.y), ImVec2(wp.x + width - 1, wp.y + height),
                                        ImGui::ColorConvertFloat4ToU32(Border));

    // logo
    ImGui::SetCursorPos(ImVec2(22, 22));
    ImGui::PushFont(g_fonts.heading);
    ImGui::TextColored(Green, "Verdant");
    ImGui::SameLine(0, 0);
    ImGui::TextColored(Ink, "Voice");
    ImGui::PopFont();
    ImGui::SetCursorPosX(24);
    widgets::MutedText("real-time voice studio");

    ImGui::Dummy(ImVec2(0, 18));

    float navW = width - 24;
    ImGui::SetCursorPosX(12);
    if (widgets::NavItem(icon::Home, "Studio", page_ == Page::Home, navW)) switchPage(Page::Home);
    ImGui::SetCursorPosX(12);
    if (widgets::NavItem(icon::Headphone, "Devices", page_ == Page::Devices, navW)) switchPage(Page::Devices);
    ImGui::SetCursorPosX(12);
    if (widgets::NavItem(icon::Music, "Models", page_ == Page::Models, navW)) switchPage(Page::Models);
    ImGui::SetCursorPosX(12);
    if (widgets::NavItem(icon::Settings, "Settings", page_ == Page::Settings, navW)) switchPage(Page::Settings);

    // bottom status
    ImGui::SetCursorPos(ImVec2(22, height - 58));
    widgets::StatusDot(converting_, "Converting", engine_.running() ? "Monitoring" : "Idle");
    ImGui::SetCursorPosX(22);
    if (converting_)
        widgets::MutedText("inference %.0f ms", pipeline_.lastInferMs());
    else
        widgets::MutedText(rvc_.ready() ? "model ready" : "no model loaded");

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::drawHome() {
    widgets::PageEnter("home");

    ImGui::PushFont(g_fonts.heading);
    ImGui::TextUnformatted("Studio");
    ImGui::PopFont();
    widgets::MutedText("Convert your voice in real time — speak or sing.");
    ImGui::Dummy(ImVec2(0, 8));

    float fullW = ImGui::GetContentRegionAvail().x;

    // ---- main card: convert button + waveform ----
    if (widgets::BeginCard("main", ImVec2(fullW, 0))) {
        float cardW = ImGui::GetContentRegionAvail().x;

        // centered convert button
        float d = 96.0f;
        ImGui::SetCursorPosX((cardW - d) * 0.5f + ImGui::GetStyle().WindowPadding.x);
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::SetCursorPosX((cardW - d) * 0.5f + ImGui::GetStyle().WindowPadding.x);
        if (widgets::ConvertButton("##convert", converting_, d)) toggleConvert();

        ImGui::Dummy(ImVec2(0, 2));
        const char* hint = converting_ ? "Click to stop" : (rvc_.ready() ? "Click to convert" : "Load a model to begin");
        ImGui::PushFont(g_fonts.small_);
        float hw = ImGui::CalcTextSize(hint).x;
        ImGui::SetCursorPosX((cardW - hw) * 0.5f + ImGui::GetStyle().WindowPadding.x);
        ImGui::TextColored(InkSoft, "%s", hint);
        ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 8));
        static float wave[480];
        engine_.snapshotWaveform(wave, 480);
        widgets::Waveform("##wave", wave, 480, ImVec2(cardW, 64), engine_.running());
    }
    widgets::EndCard();

    ImGui::Dummy(ImVec2(0, 4));

    // ---- levels + pitch, two columns ----
    float colW = (fullW - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

    if (widgets::BeginCard("levels", ImVec2(colW, 0))) {
        widgets::SectionTitle(icon::Volume, "Levels");
        float w = ImGui::GetContentRegionAvail().x;
        widgets::MutedText("Microphone");
        widgets::VUMeter("in", engine_.inputLevel(), engine_.inputPeak(), ImVec2(w, 12));
        ImGui::Dummy(ImVec2(0, 4));
        widgets::MutedText("Converted output");
        widgets::VUMeter("out", engine_.outputLevel(), engine_.outputPeak(), ImVec2(w, 12));
        ImGui::Dummy(ImVec2(0, 6));
        widgets::SliderRow("Gain", &engine_.outputGain, 0.0f, 2.0f, "%.2fx");
    }
    widgets::EndCard();

    ImGui::SameLine();

    if (widgets::BeginCard("voice", ImVec2(colW, 0))) {
        widgets::SectionTitle(icon::Mic, "Voice");
        int pitch = rvc_.pitchSemitones;
        if (widgets::SliderRowInt("Pitch", &pitch, -24, 24, "%+d st"))
            rvc_.pitchSemitones = pitch;
        widgets::MutedText("Raise pitch (+12) for male-to-female conversion.");
        ImGui::Dummy(ImVec2(0, 6));
        if (converting_) {
            double total = pipeline_.chunkMs.load() + pipeline_.lastInferMs();
            ImGui::PushFont(g_fonts.display);
            ImGui::TextColored(Green, "%.0f", total);
            ImGui::PopFont();
            ImGui::SameLine();
            widgets::MutedText("ms\nlatency");
        } else {
            widgets::MutedText(rvc_.ready() ? "Ready — press convert." : "No model loaded yet.");
        }
    }
    widgets::EndCard();

    widgets::PageLeave();
}

void App::drawDevices() {
    widgets::PageEnter("devices");

    ImGui::PushFont(g_fonts.heading);
    ImGui::TextUnformatted("Devices");
    ImGui::PopFont();
    widgets::MutedText("Pick your microphone and where the converted voice goes (route to VB-Cable for OBS).");
    ImGui::Dummy(ImVec2(0, 4));

    if (widgets::GhostButton("  Refresh devices  ")) {
        bool wasRunning = engine_.running();
        engine_.stop();
        engine_.refreshDevices();
        if (wasRunning) startAudio();
    }
    ImGui::SameLine();
    if (engine_.running()) {
        if (widgets::GhostButton("  Stop audio  ")) { engine_.setProcessing(false); converting_ = false; engine_.stop(); }
    } else {
        if (widgets::PrimaryButton("  Start audio  ")) startAudio();
    }
    ImGui::Dummy(ImVec2(0, 6));

    float fullW = ImGui::GetContentRegionAvail().x;

    // ---- virtual microphone status ----
    // Prefer our own driver ("VerdantVoice Output"); fall back to VB-Cable.
    int cableIdx = -1;
    bool ownDriver = false;
    {
        auto& devs = engine_.playbackDevices();
        for (int i = 0; i < (int)devs.size(); i++) {
            if (devs[i].name.find("VerdantVoice") != std::string::npos) {
                cableIdx = i; ownDriver = true; break;
            }
        }
        if (cableIdx < 0) {
            for (int i = 0; i < (int)devs.size(); i++) {
                if (devs[i].name.find("CABLE Input") != std::string::npos ||
                    devs[i].name.find("VB-Audio") != std::string::npos) { cableIdx = i; break; }
            }
        }
    }
    if (widgets::BeginCard("virtualmic", ImVec2(fullW, 0))) {
        if (cableIdx >= 0) {
            widgets::SectionTitle(icon::Check, ownDriver ? "VerdantVoice virtual microphone ready" : "Virtual cable detected (VB-Cable)");
            if (ownDriver)
                widgets::MutedText("Route output to \"VerdantVoice Output\" below, then pick \"VerdantVoice Microphone\" in OBS/Discord.\nYour real voice stays inside this app — only the converted voice reaches the virtual mic.");
            else
                widgets::MutedText("Send output to \"CABLE Input\" below, then pick \"CABLE Output\" as the microphone in OBS/Discord.");
            if (playbackIdx_ != cableIdx) {
                ImGui::Dummy(ImVec2(0, 2));
                if (widgets::PrimaryButton("  Route output to virtual mic  ")) {
                    playbackIdx_ = cableIdx;
                    if (engine_.running()) startAudio();
                    saveConfig();
                }
            }
        } else {
            widgets::SectionTitle(icon::Warning, "Virtual microphone not installed");
            widgets::MutedText("A virtual cable creates a private mic device so your real voice never reaches the stream.\nOne click installs the free, signed VB-Cable driver (downloaded from vb-audio.com).");
            ImGui::Dummy(ImVec2(0, 2));
            int st = cableInstall_.load();
            if (st == 1) {
                widgets::StatusDot(true, "Downloading VB-Cable from vb-audio.com...", "");
            } else if (st == 2) {
                widgets::StatusDot(true, "Installer running — approve the admin prompt and click \"Install Driver\"", "");
            } else {
                if (st == -1) {
                    ImGui::TextColored(Red, "Install failed — try again or download manually from vb-audio.com/Cable");
                    ImGui::Dummy(ImVec2(0, 2));
                }
                if (widgets::PrimaryButton("  Install virtual cable now (free)  "))
                    installVbCable();
                ImGui::SameLine();
                if (widgets::GhostButton("  Use our kernel driver instead  "))
                    showToast("Run driver\\install-driver.ps1 as admin (needs test-signing + reboot)");
            }
        }
    }
    widgets::EndCard();

    ImGui::Dummy(ImVec2(0, 2));
    float colW = (fullW - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

    if (widgets::BeginCard("inputs", ImVec2(colW, 0))) {
        widgets::SectionTitle(icon::Mic, "Input");
        float w = ImGui::GetContentRegionAvail().x;
        auto& devs = engine_.captureDevices();
        for (int i = 0; i < (int)devs.size(); i++) {
            char id[32]; snprintf(id, sizeof(id), "##cap%d", i);
            if (widgets::SelectCard(id, icon::Mic, devs[i].name.c_str(),
                                    devs[i].isDefault ? "System default" : "Capture device",
                                    captureIdx_ == i, w)) {
                captureIdx_ = i;
                if (engine_.running()) startAudio();
            }
        }
        if (devs.empty()) widgets::MutedText("No capture devices found.");
    }
    widgets::EndCard();

    ImGui::SameLine();

    if (widgets::BeginCard("outputs", ImVec2(colW, 0))) {
        widgets::SectionTitle(icon::Speaker, "Output");
        float w = ImGui::GetContentRegionAvail().x;
        auto& devs = engine_.playbackDevices();
        for (int i = 0; i < (int)devs.size(); i++) {
            char id[32]; snprintf(id, sizeof(id), "##play%d", i);
            bool isCable = devs[i].name.find("CABLE") != std::string::npos ||
                           devs[i].name.find("Cable") != std::string::npos;
            if (widgets::SelectCard(id, icon::Speaker, devs[i].name.c_str(),
                                    isCable ? "Virtual cable — route this to OBS" :
                                    (devs[i].isDefault ? "System default" : "Playback device"),
                                    playbackIdx_ == i, w)) {
                playbackIdx_ = i;
                if (engine_.running()) startAudio();
            }
        }
        if (devs.empty()) widgets::MutedText("No playback devices found.");
    }
    widgets::EndCard();

    widgets::PageLeave();
}

void App::drawModels() {
    widgets::PageEnter("models");

    ImGui::PushFont(g_fonts.heading);
    ImGui::TextUnformatted("Models");
    ImGui::PopFont();
    widgets::MutedText("VerdantVoice runs RVC voices exported to ONNX. You need the ContentVec encoder once, plus a voice model.");
    ImGui::Dummy(ImVec2(0, 6));

    float fullW = ImGui::GetContentRegionAvail().x;

    if (widgets::BeginCard("encoder", ImVec2(fullW, 0))) {
        widgets::SectionTitle(icon::Folder, "ContentVec encoder");
        widgets::MutedText(rvc_.encoderLoaded() ? "Loaded: %s" : "Not loaded. %s",
                           rvc_.encoderLoaded() ? narrow(encoderPath_).c_str()
                                                : "Download contentvec.onnx (500-dim) once and select it here.");
        ImGui::Dummy(ImVec2(0, 2));
        if (widgets::PrimaryButton("  Select encoder (.onnx)  ")) {
            auto p = openFileDialog(L"ONNX model\0*.onnx\0\0");
            if (!p.empty()) {
                encoderPath_ = p;
                if (rvc_.loadEncoder(p)) { showToast("Encoder loaded"); saveConfig(); }
                else showToast(rvc_.lastError());
            }
        }
    }
    widgets::EndCard();

    ImGui::Dummy(ImVec2(0, 2));

    if (widgets::BeginCard("voicemodel", ImVec2(fullW, 0))) {
        widgets::SectionTitle(icon::Music, "Voice model");
        widgets::MutedText(rvc_.modelLoaded() ? "Loaded: %s" : "Not loaded. %s",
                           rvc_.modelLoaded() ? narrow(modelPath_).c_str()
                                              : "Train in RVC, export the .pth to ONNX, then select it here.");
        ImGui::Dummy(ImVec2(0, 2));
        if (widgets::PrimaryButton("  Select voice model (.onnx)  ")) {
            auto p = openFileDialog(L"ONNX model\0*.onnx\0\0");
            if (!p.empty()) { loadModelAndIndex(p); saveConfig(); }
        }
        if (rvc_.modelLoaded()) {
            ImGui::SameLine();
            if (rvc_.indexLoaded())
                widgets::MutedText("  index: on (strong target match)");
            else
                widgets::MutedText("  index: none (weaker match)");
        }
        ImGui::Dummy(ImVec2(0, 6));

        // model sample rate
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Model sample rate");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140);
        const char* srs[] = { "32000", "40000", "48000" };
        int srIdx = rvc_.modelSampleRate == 32000 ? 0 : rvc_.modelSampleRate == 48000 ? 2 : 1;
        if (ImGui::Combo("##sr", &srIdx, srs, 3))
            rvc_.modelSampleRate = srIdx == 0 ? 32000 : srIdx == 2 ? 48000 : 40000;

        ImGui::SameLine(0, 24);
        bool gpu = rvc_.useGpu;
        if (widgets::ToggleSwitch("GPU (DirectML)##gpu", &gpu)) {
            rvc_.useGpu = gpu;
            showToast("Takes effect next time a model is loaded");
        }

        if (rvc_.modelLoaded()) {
            ImGui::Dummy(ImVec2(0, 4));
            widgets::MutedText("%s", rvc_.info().c_str());
        }
    }
    widgets::EndCard();

    widgets::PageLeave();
}

void App::drawSettings() {
    widgets::PageEnter("settings");

    ImGui::PushFont(g_fonts.heading);
    ImGui::TextUnformatted("Settings");
    ImGui::PopFont();
    widgets::MutedText("Latency and quality trade-offs.");
    ImGui::Dummy(ImVec2(0, 6));

    float fullW = ImGui::GetContentRegionAvail().x;

    if (widgets::BeginCard("latency", ImVec2(fullW, 0))) {
        widgets::SectionTitle(icon::Settings, "Pipeline");

        int chunk = pipeline_.chunkMs.load();
        if (widgets::SliderRowInt("Chunk size", &chunk, 320, 1000, "%d ms")) pipeline_.chunkMs = chunk;
        widgets::MutedText("Larger = safer real-time (more headroom), smaller = lower latency. 640 ms is the stable default on this GPU.");
        ImGui::Dummy(ImVec2(0, 4));

        int ctx = pipeline_.contextMs.load();
        if (widgets::SliderRowInt("Context / lookahead", &ctx, 40, 240, "%d ms")) pipeline_.contextMs = ctx;
        widgets::MutedText("Audio kept on each side of every block so it converts with full context (no edge artifacts). 80 ms is the sweet spot.");
        ImGui::Dummy(ImVec2(0, 4));

        int xf = pipeline_.crossfadeMs.load();
        if (widgets::SliderRowInt("Crossfade", &xf, 10, 120, "%d ms")) pipeline_.crossfadeMs = xf;
        widgets::MutedText("Seam crossfade between chunks — hides joins while singing.");
        ImGui::Dummy(ImVec2(0, 4));

        float ir = rvc_.indexRate;
        if (widgets::SliderRow("Index rate", &ir, 0.0f, 1.0f, "%.2f")) rvc_.indexRate = ir;
        widgets::MutedText(rvc_.indexLoaded()
            ? "How strongly to match the target voice (0.75 recommended). Higher = less of your own voice."
            : "No index loaded for this model — this control has no effect.");
    }
    widgets::EndCard();

    ImGui::Dummy(ImVec2(0, 2));

    if (widgets::BeginCard("stats", ImVec2(fullW, 0))) {
        widgets::SectionTitle(icon::Warning, "Diagnostics");
        widgets::MutedText("Inference: %.1f ms / chunk    Pipeline: %.1f ms    Underruns: %d",
                           pipeline_.lastInferMs(), pipeline_.lastChunkMs(), engine_.underruns.load());
        widgets::MutedText("Audio: %s @ 48 kHz mono", engine_.running() ? "running" : "stopped");
        ImGui::Dummy(ImVec2(0, 4));
        if (widgets::GhostButton("  Save settings now  ")) { saveConfig(); showToast("Saved"); }
    }
    widgets::EndCard();

    widgets::PageLeave();
}
