// (2026-12-22, TURBO8 / FL1) What each slow frame waited for (_tools/tests/frame_log_test.cpp). The rules and the lines alone here, no Vulkan; the numbers come
// from vk_replay.cpp (frame_times_present), once a present on the replay's thread.
//   - always with RX_VK_TURBO=1: one line every 600 presents with frames over 17.9 ms in them: how many, held by whom, with how many draws and new textures,
//     and how many while the camera turned, and the worst of them,
//   - with them (2026-12-23, TURBO9 / ST1) the stops: frames of 100 ms and more while the game was being drawn, how many, how long together, and the longest,
//   - RX_VK_FRAME_TIMES=1 (a test's): every frame, a line each, in ps5_frames.csv beside the samples, added every half a minute by a thread of its own, in one
//     write. (TURBO8 wrote it through a stream with no buffer: byte by byte on the console, a write each, and a new thread every half a minute while the ones
//     before were still at it: every other file call waited up to a second or two. turbo8.log)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "note_writer.h"   // (write_whole)

namespace frame_log {

struct Frame {
    int64_t present = 0;
    float wall = 0;                            // (ms since the present before)
    float replay = 0, record = 0, room = 0;    // (the replay's thread: its jobs, run_submit's part of them, its waits for the GPU among them)
    float gpu = 0;                             // (the GPU's, as its timestamps came in: a frame or two late)
    float main_record = 0, main_gpu = 0;       // (the game's main thread: its waits for the replay, and for the GPU)
    float upload = 0, upload_mb = 0, turn = 0; // (textures' uploads; degrees the camera turned)
    float make = 0, drain = 0, off = 0;        // (FL2: the textures made, their uploads in it; the replay's thread: waiting for the recorder, and off its core in all)
    int32_t draws = 0, dispatches = 0, uploads = 0, made = 0, pipelines = 0;
    int32_t way = 0;                           // (the read ahead's: HT1)
};

enum Held { kReplay, kGpu, kGame, kHeldBy };
/// Whom a frame waited for: the replay's thread or the GPU, when one of them worked for nearly all of it; else the game's own threads
inline Held held(const Frame& f) {
    const float replay = f.replay - f.room;
    if (replay >= 0.90f * f.wall && replay >= f.gpu - 1.0f) return kReplay;
    if (f.gpu >= 0.92f * f.wall) return kGpu;
    if (replay >= 0.90f * f.wall) return kReplay;
    return kGame;
}

class Census {
public:
    static constexpr float kSlow = 17.9f, kStall = 100.0f, kTurn = 0.5f;   // (ms: a frame at 60 takes 16.7; a load is not a frame. Degrees a frame)
    static constexpr int kWorst = 3;

    void add(const Frame& f) {
        frames_++;
        if (f.wall >= kStall && f.draws >= 300) {   // (ST1)
            stops_++, stopped_ += f.wall;
            if (stops_ == 1 || f.wall > longest_.wall) longest_ = f;
        }
        if (f.wall < kSlow || f.wall >= kStall || f.draws < 300) return;
        By& b = by_[held(f)];
        b.n++, b.wall += f.wall, b.draws += f.draws, b.fresh += f.made > 0 || f.uploads > 1, b.turning += f.turn >= kTurn;
        int at = kWorst;
        while (at > 0 && (at > nworst_ || worst_[at - 1].wall < f.wall)) at--;
        if (at >= kWorst) return;
        for (int i = kWorst - 1; i > at; i--) worst_[i] = worst_[i - 1];
        worst_[at] = f, nworst_ = std::min(nworst_ + 1, kWorst);
    }
    int slow() const { return by_[0].n + by_[1].n + by_[2].n; }
    int by(Held h) const { return by_[h].n; }
    const Frame* worst(int i) const { return i < nworst_ ? &worst_[i] : nullptr; }
    int stops() const { return stops_; }
    /// The lines for the log, and a new count
    std::vector<std::string> take() {
        std::vector<std::string> out;
        if (stops_) {
            const Frame& f = longest_;
            char line[700];
            snprintf(line, sizeof line, "vk: stops: %d of %d frames took %.0f ms or more, %.0f ms together; the longest, present %lld, %.0f ms: the render thread worked %.0f of it (%.0f "
                     "recording, %.0f waiting for room, %.0f for the recorder, %.0f off its core in all), the GPU %.0f, the game's main thread waited %.0f for the recording and %.0f for "
                     "the GPU; %d draws, %d dispatches, %d uploads (%.1f MB, %.0f ms), %d textures made (%.0f ms), %d pipelines (ST1)", stops_, frames_, kStall, stopped_,
                     (long long)f.present, f.wall, f.replay, f.record, f.room, f.drain, f.off, f.gpu, f.main_record, f.main_gpu, f.draws, f.dispatches, f.uploads, f.upload_mb,
                     f.upload, f.made, f.make, f.pipelines);
            out.push_back(line);
        }
        if (slow()) {
            static const char* const who[kHeldBy] = {"the render thread", "the GPU", "the game's own threads"};
            char line[900];
            int k = snprintf(line, sizeof line, "vk: slow frames: %d of %d took over %.1f ms:", slow(), frames_, kSlow);
            for (int i = 0; i < kHeldBy; i++)
                if (const By& b = by_[i]; b.n && k < (int)sizeof line - 200)
                    k += snprintf(line + k, sizeof line - (size_t)k, " %d held by %s (%.1f ms on average, %.0f draws; %d with new textures, %d while the camera turned);",
                                  b.n, who[i], b.wall / b.n, (double)b.draws / b.n, b.fresh, b.turning);
            snprintf(line + k, sizeof line - (size_t)k, " (FL1)");
            out.push_back(line);
            for (int i = 0; i < nworst_; i++) {
                const Frame& f = worst_[i];
                snprintf(line, sizeof line, "vk: slow frame %d: present %lld, %.1f ms: the render thread %.1f (%.1f of it recording, %.1f waiting for room, %.1f for the recorder, %.1f off "
                         "its core in all), the GPU %.1f, the game's main thread waited %.1f for the recording and %.1f for the GPU; %d draws, %d dispatches; %d uploads (%.2f MB, %.1f "
                         "ms), %d textures made (%.1f ms), %d pipelines; the camera turned %.1f degrees (FL1)", i + 1, (long long)f.present, f.wall, f.replay, f.record, f.room,
                         f.drain, f.off, f.gpu, f.main_record, f.main_gpu, f.draws, f.dispatches, f.uploads, f.upload_mb, f.upload, f.made, f.make, f.pipelines, f.turn);
                out.push_back(line);
            }
        }
        for (By& b : by_) b = {};
        frames_ = nworst_ = stops_ = 0, stopped_ = 0;
        return out;
    }

private:
    struct By {
        int n = 0, fresh = 0, turning = 0;
        double wall = 0;
        int64_t draws = 0;
    };
    By by_[kHeldBy];
    Frame worst_[kWorst], longest_;
    int frames_ = 0, nworst_ = 0, stops_ = 0;
    double stopped_ = 0;
};

/// The angle between two directions, in degrees (0 when one is none)
inline float degrees(const float a[3], const float b[3]) {
    const double na = std::sqrt((double)a[0] * a[0] + (double)a[1] * a[1] + (double)a[2] * a[2]), nb = std::sqrt((double)b[0] * b[0] + (double)b[1] * b[1] + (double)b[2] * b[2]);
    if (!(na > 1e-6) || !(nb > 1e-6)) return 0;
    const double cx = (double)a[1] * b[2] - (double)a[2] * b[1], cy = (double)a[2] * b[0] - (double)a[0] * b[2], cz = (double)a[0] * b[1] - (double)a[1] * b[0];
    return (float)(std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2]) * 57.29577951308232);
}

inline const char* csv_head() {
    return "present,wall,replay,record,room,gpu,main_record,main_gpu,draws,dispatches,uploads,upload_ms,upload_mb,made,pipelines,turn,way,make_ms,drain,off\n";
}
inline int csv_row(char* b, size_t n, const Frame& f) {
    return snprintf(b, n, "%lld,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%.2f,%.2f,%d,%d,%.2f,%d,%.2f,%.2f,%.2f\n", (long long)f.present, f.wall, f.replay, f.record,
                    f.room, f.gpu, f.main_record, f.main_gpu, f.draws, f.dispatches, f.uploads, f.upload, f.upload_mb, f.made, f.pipelines, f.turn, f.way, f.make, f.drain, f.off);
}
/// Frames added to the file (a first call's: a new one)
inline bool csv_write(const char* path, const std::vector<Frame>& frames, bool fresh) {
    std::string all = fresh ? csv_head() : "";
    all.reserve(all.size() + frames.size() * 128);
    char row[256];
    for (const Frame& f : frames) all.append(row, (size_t)std::clamp(csv_row(row, sizeof row, f), 0, (int)sizeof row - 1));
    FILE* f = fopen(path, fresh ? "wb" : "ab");
    if (!f) return false;
    const bool ok = note_writer::write_whole(f, all.data(), all.size());
    return fclose(f) == 0 && ok;
}

}   // namespace frame_log
