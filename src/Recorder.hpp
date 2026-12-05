#pragma once

// Platform-independent clip logic. No Geode headers here on purpose (see ObsClient.hpp).

#include <chrono>
#include <string>
#include <vector>

#include "obs/ObsClient.hpp"

namespace recorder {

    struct ClipJob {
        obs::Config obs;
        // How long to keep recording after the level is beaten (end animation, "Level Complete!" text)
        double saveDelaySeconds = 14.0;
        // When the winning attempt started (steady clock)
        std::chrono::steady_clock::time_point attemptStart;
        // Extra seconds kept before the attempt started
        double prerollSeconds = 1.0;
        // Cut the clip down to just the winning attempt (needs ffmpeg)
        bool trim = true;
        std::string ffmpegPath; // empty = look for "ffmpeg" on PATH
        bool keepOriginal = false;
        // Used for the file name
        std::string levelName;
        int attempts = 0;
    };

    struct JobResult {
        bool success = false;
        bool warning = false;   // saved, but not exactly as requested (e.g. untrimmed)
        std::string message;
        std::string path;
    };

    // Blocking - run these on a background thread.
    JobResult saveCompletionClip(ClipJob const& job);
    JobResult ensureReplayBuffer(obs::Config const& config);

    // Helpers (exposed for tests)
    std::string sanitizeFileName(std::string const& name);
    // Runs a program and waits for it. Returns the exit code, or -1 if it could not be started.
    int runProcess(std::vector<std::string> const& args);
}
