#pragma once
// Application: wires up the audio engine, analysis, practice and song library, and draws the whole UI.
#include <imgui.h>

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "analysis/Analyzer.h"
#include "audio/Engine.h"
#include "practice/PhraseTrainer.h"
#include "practice/Practice.h"
#include "song/Song.h"
#include "ui/FileDialog.h"
#include "ui/Library.h"
#include "ui/Settings.h"

namespace gs {

struct AppOptions {
    bool simulate = false;  // no-sound-card mode
    bool demo = false;      // demo: a simulated player plays the current song (no-sound-card mode only)
    std::string song;       // song to import and open at startup
    std::string device;     // overrides the sound card from the settings
    std::string preset;     // preset name to load at startup
    int tab = -1;
    bool autoplay = false;
    int phrase = 0;         // > 0: start the phrase trainer on this phrase (1-based) after opening
    bool stage = false;     // start with the practice view filling the window
    float dpiScale = 1.f;  // UI scale suggested by the screen DPI
};

enum class Tab { Rack = 0, Practice, Tuner, Looper, Settings, Strum, Count };

// Registers the Chinese catalog for UI strings (ui/I18nZh.cpp)
void registerUiTranslations();

namespace scene {
class GuitarScene;
}

class App {
public:
    explicit App(const AppOptions& opt);
    ~App();
    bool init();
    void frame();  // called every frame after ImGui::NewFrame()
    void onDropFile(const std::string& path);
    void shutdown();
    bool quitRequested() const { return quit_; }
    bool takeScaleChange() {
        bool c = scaleDirty_;
        scaleDirty_ = false;
        return c;
    }
    float uiScale() const { return settings_.uiScale; }
    // Whether the window should be fullscreen (F11, or the view's fullscreen button); main() applies it
    bool wantsFullscreen() const { return windowFull_; }
    void setFullscreen(bool on) { windowFull_ = on; }
    void setUiScale(float scale);
    void setLanguage(int lang);  // 0 English, 1 Chinese
    // main() reports the window state before exiting so it can be restored next time
    void setWindowState(int w, int h, bool maximized) {
        settings_.winW = w;
        settings_.winH = h;
        settings_.winMax = maximized;
    }

private:
    // ---- UI ----
    void drawTopBar(float h);
    void drawNav(float w);
    void drawRack();
    void drawFxCard(int idx, float cardW, float cardH);
    float fxCardHeight(const Effect& fx, float cardW) const;
    void drawAddFxPopup();
    void drawPractice();
    void drawLibrary(float w);
    void drawSongHeader();
    void drawTransport();
    void drawMetronomeOptions(float width);  // metronome volume, count-in and ending beats (practice popup + Settings)
    void drawTimeline(float h);
    void drawHighway(ImVec2 size);
    void drawHighway3D(ImVec2 size);  // Lane3DView.cpp
    bool drawNeck3D(ImVec2 size);  // Neck3DView.cpp: the OpenGL guitar scene; false if it cannot run (draw the simple view)
    void drawLaneHud(ImDrawList* dl, ImVec2 p, ImVec2 q);  // section, streak, count-in, banner over a 3D view
    void spawnSparks(ImVec2 at, ImU32 col, int count, int seed);
    void drawSparks(ImDrawList* dl, float dt);
    void drawLaneBanner(ImDrawList* dl, ImVec2 p, ImVec2 q);
    void drawPhraseTrainerMenu();
    void drawTrainerPanel(ImVec2 size);
    void drawPitchRoll(ImVec2 size);
    void drawInfoPanel(ImVec2 size);
    void drawSummaryPopup();
    void drawTuner();
    void drawLooper();
    void drawSettings();
    void drawStrum();
    void drawStrumTimeline(ImVec2 size, double heard);
    void drawStrumResults();
    void drawStrumLineUp(double heard);
    void drawToasts();
    void drawWelcome();

    // ---- logic ----
    void startAudio();
    void restartAudio();
    void applyInputSettings(bool force);
    void applyOutputSettings(bool force);
    static void setPulsePort(const std::string& port);
    void pollDevices();
    bool openSong(const std::string& path, bool autoStart, int track = -1);
    void importSong(const std::string& path);
    void pasteSong();
    void scanPresets();
    bool loadPresetNamed(const std::string& name);
    void saveCurrentPreset(const std::string& name);
    void handleShortcuts();
    void toast(const std::string& msg, bool error = false);
    void syncPractice();
    void refreshPhrases();  // rebuilds the phrase list when the timeline changes
    void startTrainer(int phrase);
    void stopTrainer();
    void stepTrainer();     // every frame: score finished loops and change the speed
    void laneBanner(const std::string& text, ImU32 col);
    std::string phraseLabel(int i) const;
    void autoGainStep();
    void beginStrum(bool lineUp);
    void stopStrum();
    void stepStrum();     // every frame: collect strums, score, finish
    void strumKeys();
    void setLineUp(float ms);  // saves the timing correction, keeping the old value to revert to
    bool strumActive() const { return strumId_ != 0; }
    double strumHeard();  // seconds since the run's first click, as the player hears it (negative before it)
    float songBpm() const;
    int nextEventIndex() const;
    // Song position the player hears right now: the transport runs ahead of the speakers/headphones by the output
    // latency (a few ms on the sound card, ~0.2 s over Bluetooth). Updated once per frame.
    void updateHeardPosition();
    std::string outputLabel(const std::string& sink) const;  // "Sound card" / the device's description

    AppOptions opt_;
    Settings settings_;
    Analyzer analyzer_;
    Practice practice_{analyzer_};
    Engine engine_;
    Library library_;
    FileDialog fileDlg_;

    bool quit_ = false, scaleDirty_ = false, inited_ = false;
    Tab tab_ = Tab::Practice;

    // Presets
    struct PresetItem {
        PresetData data;
        bool builtin;
        std::string path;
    };
    std::vector<PresetItem> presets_;
    std::string curPreset_;
    char presetName_[128] = {0};
    bool addFxOpen_ = false;
    int addFxInsertAt_ = -1;
    int irTargetSlot_ = -1;  // id of the effect waiting for the IR file dialog

    // Practice
    std::shared_ptr<Song> song_;
    std::string songPath_;
    std::vector<TrackInfo> tracks_;
    int track_ = -1;
    double autoPlayAt_ = -1;
    std::vector<EventResult> results_;
    PracticeStats stats_;
    std::vector<PitchPoint> pitchHist_;
    bool showSummary_ = false;
    PassSummary lastSummary_;
    float libFilterLevel_ = 0;
    char libFilter_[64] = {0};
    bool loopSetMode_ = false;
    double loopDragStart_ = -1;

    // Phrases and the phrase trainer
    std::vector<phrase::Phrase> phrases_;
    const SongTimeline* phrasesTl_ = nullptr;
    const Song* phrasesSong_ = nullptr;
    std::vector<int> phraseBest_;     // best per phrase (saved)
    std::vector<int> lastPhraseAcc_;  // per phrase, the pass in the summary popup
    bool trainerOn_ = false;
    float stringDim_[6] = {};  // 3D view: the strings' dimming, eased (Neck3DView.cpp)
    bool stage_ = false;       // the practice view fills the window (PracticeView.cpp: drawStage)
    bool windowFull_ = false;  // the window itself is fullscreen
    void drawStage();
    void drawNextCard(ImVec2 p, ImVec2 q);  // full view: the floating "next note / chord" card
    int cardEv_ = -1;        // the event the card shows
    double cardAt_ = -10;    // when it changed (for the slide-in)
    int cardFlash_ = 0;      // how the one before went: 1 hit, -1 missed
    void drawPracticeView(ImVec2 size);  // the 3D (or 2D) note view with its fullscreen button
    int phrasePick_ = 0;              // phrase selected in the trainer menu
    phrase::Trainer trainer_;
    int trainerLastPass_ = 0;         // passes up to this number are already scored
    float trainerPrevSpeed_ = 1.f;    // speed to restore when the trainer stops
    std::string bannerText_;
    ImU32 bannerCol_ = 0;
    double bannerAt_ = -10;
    // 3D lane
    struct Spark {
        ImVec2 pos, vel;
        float life;
        ImU32 col;
    };
    std::vector<Spark> sparks_;
    std::vector<Judge> laneJudged_;   // per event, the judgment already shown (sparks fire on a change)
    const SongTimeline* laneTl_ = nullptr;
    float laneFocus_ = 0;             // 3D camera: point along the neck it centres on (mm from the nut, smoothed)
    float laneSpan_ = 230;            // 3D camera: length of neck it frames (mm, smoothed)
    // OpenGL guitar scene (the 3D view)
    std::unique_ptr<scene::GuitarScene> neckScene_;
    std::string neckError_;
    bool neckCamOpen_ = false;
    bool neckFollow_ = true;          // the camera follows the frets coming up
    float glFocus_ = 9.f, glSpan_ = 21.f;  // what it frames along the neck (cm, smoothed)
    const SongTimeline* glTl_ = nullptr;   // song the framing was set for

    // Strum trainer
    enum class StrumView { Timeline, Results, LineUp };
    StrumView strumView_ = StrumView::Timeline;
    strum::Run strumRun_;
    strum::Summary strumResult_;
    strum::OnsetFilter strumFilter_;
    SpscRing<uint64_t> strumOnsets_{1024};  // analysis thread -> UI (engine frames)
    uint32_t strumId_ = 0;                  // click track run, 0 = not running
    bool strumLineUp_ = false;              // the run is a "line up timing" measurement
    std::vector<double> lineUpStrums_;
    int lineUpState_ = 0;                   // 0 ready, 1 measured, 2 too few strums
    float lineUpMs_ = 0;

    // Meters
    float inPeakHold_ = -120, outPeakHold_ = -120;

    // Sound card input
    std::vector<std::string> inputSources_;
    std::vector<bool> jackState_;
    std::string activeSource_;
    double lastPoll_ = 0;
    bool hpPlugged_ = false, outputInit_ = false;
    int lastOutputTarget_ = -1;
    double signalSeenAt_ = -100;
    int lastXruns_ = 0;
    double xrunWarnUntil_ = 0;

    // Auto-gain wizard
    int agState_ = 0;  // 0 off, 1 measuring, 2 done
    bool agOk_ = false;
    double agStart_ = 0;
    float agPeak_ = -120;
    std::string agMsg_;

    // Toasts
    struct Toast {
        std::string msg;
        bool error;
        double until;
    };
    std::deque<Toast> toasts_;
    std::string sysAudioMsg_;
    std::vector<PulseSink> sinks_;  // PulseAudio playback devices (refreshed while Settings is open)
    double sinksTime_ = -10;
    std::deque<std::pair<uint64_t, double>> posHist_;  // (engine frame, transport position) once per frame
    const SongTimeline* posHistTl_ = nullptr;
    double heardPos_ = 0;
    bool welcomeShown_ = false;
    bool limiterUi_ = true;
};

}  // namespace gs
