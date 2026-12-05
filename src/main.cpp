#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <chrono>
#include <thread>

#include "Recorder.hpp"

using namespace geode::prelude;

namespace {
    using Clock = std::chrono::steady_clock;

    bool recordingEnabled() {
        return Mod::get()->getSettingValue<bool>("enabled");
    }

    void setRecordingEnabled(bool value) {
        Mod::get()->setSettingValue<bool>("enabled", value);
    }

    // Read settings on the main thread; the worker threads only get copies.
    obs::Config obsConfig() {
        auto mod = Mod::get();
        obs::Config config;
        config.host = mod->getSettingValue<std::string>("obs-host");
        config.port = static_cast<int>(mod->getSettingValue<int64_t>("obs-port"));
        config.password = mod->getSettingValue<std::string>("obs-password");
        return config;
    }

    void notify(std::string message, NotificationIcon icon, float seconds = 3.f) {
        queueInMainThread([message = std::move(message), icon, seconds] {
            Notification::create(message, icon, seconds)->show();
        });
    }

    // Makes sure OBS is reachable and its Replay Buffer is running.
    void prepareObs() {
        std::thread([config = obsConfig()] {
            auto result = recorder::ensureReplayBuffer(config);
            if (!result.success) {
                log::warn("OBS not ready: {}", result.message);
                notify(result.message, NotificationIcon::Error, 6.f);
            }
        }).detach();
    }

    bool isDemon(GJGameLevel* level) {
        return level && (level->m_demon.value() > 0 || level->m_stars.value() >= 10);
    }

    bool shouldRecord(GJGameLevel* level) {
        if (recordingEnabled()) return true;
        return Mod::get()->getSettingValue<bool>("always-record-demons") && isDemon(level);
    }
}

$on_mod(Loaded) {
    listenForSettingChanges<bool>("enabled", [](bool enabled) {
        if (enabled) {
            Notification::create("Completion recording ON", NotificationIcon::Success)->show();
            prepareObs();
        }
        else {
            Notification::create("Completion recording OFF", NotificationIcon::Info)->show();
        }
    });

    listenForKeybindSettingPresses("toggle-keybind", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) {
            setRecordingEnabled(!recordingEnabled());
        }
    });
}

class $modify(RecorderPlayLayer, PlayLayer) {
    struct Fields {
        Clock::time_point attemptStart = Clock::now();
        bool clipQueued = false;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        m_fields->attemptStart = Clock::now();
        if (shouldRecord(level)) {
            prepareObs();
        }
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        // Respawning at a checkpoint (platformer levels) continues the same run,
        // so only restart the clock on a real restart from the beginning.
        if (!m_checkpointArray || m_checkpointArray->count() == 0) {
            m_fields->attemptStart = Clock::now();
        }
        m_fields->clipQueued = false;
    }

    void levelComplete() {
        PlayLayer::levelComplete();

        if (m_fields->clipQueued || !shouldRecord(m_level)) return;
        if (m_isPracticeMode) return; // practice runs aren't real completions
        if (m_isTestMode) {
            Notification::create("Not recorded: you started from a start position", NotificationIcon::Warning)->show();
            return;
        }
        m_fields->clipQueued = true;

        auto mod = Mod::get();
        recorder::ClipJob job;
        job.obs = obsConfig();
        job.attemptStart = m_fields->attemptStart;
        job.saveDelaySeconds = mod->getSettingValue<double>("save-delay");
        job.prerollSeconds = mod->getSettingValue<double>("preroll");
        job.trim = mod->getSettingValue<bool>("trim");
        job.ffmpegPath = mod->getSettingValue<std::string>("ffmpeg-path");
        job.keepOriginal = mod->getSettingValue<bool>("keep-original");
        job.levelName = std::string(m_level->m_levelName);
        job.attempts = m_level->m_attempts.value();

        // Keep this short so it doesn't sit on screen during the reaction footage
        Notification::create("GG! Recording your reaction...", NotificationIcon::Loading, 2.f)->show();

        std::thread([job = std::move(job)] {
            auto result = recorder::saveCompletionClip(job);
            if (result.success) log::info("{} ({})", result.message, result.path);
            else log::warn("{}", result.message);
            notify(
                result.message,
                !result.success ? NotificationIcon::Error : result.warning ? NotificationIcon::Warning : NotificationIcon::Success,
                5.f
            );
        }).detach();
    }
};

class $modify(RecorderPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto menu = this->getChildByID("right-button-menu");
        if (!menu) return;

        auto off = ButtonSprite::create("REC", "bigFont.fnt", "GJ_button_04.png", .55f);
        auto on = ButtonSprite::create("REC", "bigFont.fnt", "GJ_button_06.png", .55f);
        auto toggler = CCMenuItemToggler::create(off, on, this, menu_selector(RecorderPauseLayer::onToggleRecording));
        toggler->toggle(recordingEnabled());
        toggler->setID("record-toggle"_spr);
        menu->addChild(toggler);
        menu->updateLayout();
    }

    void onToggleRecording(CCObject* sender) {
        bool newValue = !recordingEnabled();
        setRecordingEnabled(newValue);
        // The toggler flips its own sprite after this callback; force it to match the setting
        Ref<CCMenuItemToggler> toggler = static_cast<CCMenuItemToggler*>(sender);
        queueInMainThread([toggler, newValue] {
            toggler->toggle(newValue);
        });
    }
};
