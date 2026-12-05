#include "Recorder.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <thread>

namespace fs = std::filesystem;

namespace recorder {

namespace {
    fs::path pathFromUtf8(std::string const& s) {
        return fs::path(std::u8string(s.begin(), s.end()));
    }

    std::string pathToUtf8(fs::path const& p) {
        auto u8 = p.u8string();
        return std::string(u8.begin(), u8.end());
    }

    std::string timestamp() {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H-%M-%S", &local);
        return buf;
    }

    fs::path uniquePath(fs::path const& dir, std::string const& stem, std::string const& ext) {
        auto candidate = dir / pathFromUtf8(stem + ext);
        std::error_code ec;
        for (int i = 2; fs::exists(candidate, ec) && i < 1000; ++i) {
            candidate = dir / pathFromUtf8(stem + " (" + std::to_string(i) + ")" + ext);
        }
        return candidate;
    }

    std::string formatSeconds(double s) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.3f", s);
        return buf;
    }
}

std::string sanitizeFileName(std::string const& name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')' || c == '!' || c == '\'') {
            out.push_back(static_cast<char>(c));
        }
        else if (c >= 0x80) {
            out.push_back(static_cast<char>(c)); // keep UTF-8 bytes
        }
        else {
            out.push_back('_');
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    if (out.empty()) out = "Level";
    if (out.size() > 80) out.resize(80);
    return out;
}

JobResult ensureReplayBuffer(obs::Config const& config) {
    JobResult result;
    std::string error;
    auto conn = obs::Connection::open(config, obs::None, error);
    if (!conn) {
        result.message = error;
        return result;
    }
    obs::Response res;
    if (!conn->request("StartReplayBuffer", matjson::Value::object(), res, error)) {
        result.message = error;
        return result;
    }
    // 500 = OutputRunning, i.e. it was already on - that's fine
    if (!res.ok && res.code != 500) {
        result.message = "OBS couldn't start the Replay Buffer: " +
            (res.comment.empty() ? "enable it in OBS Settings > Output > Replay Buffer" : res.comment);
        return result;
    }
    result.success = true;
    result.message = "Connected to OBS - Replay Buffer is running";
    return result;
}

JobResult saveCompletionClip(ClipJob const& job) {
    JobResult result;
    std::string error;

    // Connect first so a missing OBS is reported quickly
    auto conn = obs::Connection::open(job.obs, obs::Outputs, error);
    if (!conn) {
        result.message = "Clip not saved: " + error;
        return result;
    }

    // Let the end-of-level animation play out
    if (job.saveDelaySeconds > 0) {
        std::this_thread::sleep_for(std::chrono::duration<double>(job.saveDelaySeconds));
    }

    auto saveTime = std::chrono::steady_clock::now();
    obs::Response res;
    if (!conn->request("SaveReplayBuffer", matjson::Value::object(), res, error)) {
        result.message = "Clip not saved: " + error;
        return result;
    }
    if (!res.ok) {
        if (res.code == 501) { // OutputNotRunning
            result.message = "Clip not saved: OBS Replay Buffer wasn't running";
        }
        else {
            result.message = "Clip not saved: " + (res.comment.empty() ? "OBS error " + std::to_string(res.code) : res.comment);
        }
        return result;
    }

    matjson::Value eventData;
    if (!conn->waitForEvent("ReplayBufferSaved", std::chrono::seconds(30), eventData, error)) {
        result.message = "OBS saved a replay, but the mod couldn't find it: " + error;
        result.warning = true;
        return result;
    }
    conn.reset(); // done with OBS

    auto savedPathStr = eventData["savedReplayPath"].asString().unwrapOr("");
    auto savedPath = pathFromUtf8(savedPathStr);
    std::error_code ec;
    if (savedPathStr.empty() || !fs::exists(savedPath, ec)) {
        result.message = "OBS reported a replay path that doesn't exist: " + savedPathStr;
        result.warning = true;
        return result;
    }

    auto ext = pathToUtf8(savedPath.extension());
    auto stem = sanitizeFileName(job.levelName) + " - " + std::to_string(job.attempts) +
        (job.attempts == 1 ? " attempt - " : " attempts - ") + timestamp();
    auto finalPath = uniquePath(savedPath.parent_path(), stem, ext);

    if (job.trim) {
        double attemptSeconds = std::chrono::duration<double>(saveTime - job.attemptStart).count();
        double keepSeconds = attemptSeconds + job.prerollSeconds;
        auto ffmpeg = job.ffmpegPath.empty() ? std::string("ffmpeg") : job.ffmpegPath;
        int code = runProcess({
            ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
            "-sseof", "-" + formatSeconds(keepSeconds),
            "-i", savedPathStr,
            "-map", "0", "-c", "copy", "-avoid_negative_ts", "make_zero",
            pathToUtf8(finalPath),
        });
        bool ok = code == 0 && fs::exists(finalPath, ec) && fs::file_size(finalPath, ec) > 1024;
        if (ok) {
            if (!job.keepOriginal) fs::remove(savedPath, ec);
            result.success = true;
            result.path = pathToUtf8(finalPath);
            result.message = "Completion saved: " + pathToUtf8(finalPath.filename());
            return result;
        }
        fs::remove(finalPath, ec); // clean up partial output
        result.warning = true;
        result.message = code == -1
            ? "Saved untrimmed (ffmpeg not found - see mod settings): "
            : "Saved untrimmed (ffmpeg failed): ";
    }

    fs::rename(savedPath, finalPath, ec);
    auto used = ec ? savedPath : finalPath;
    result.success = true;
    result.path = pathToUtf8(used);
    if (result.message.empty()) result.message = "Completion saved: ";
    result.message += pathToUtf8(used.filename());
    return result;
}

} // namespace recorder
