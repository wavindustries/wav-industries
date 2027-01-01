#pragma once
#include <functional>
#include <memory>
#include <string>

// Records what the computer is playing, using each system's own capture service.
// Audio arrives on a background thread as interleaved stereo floats at 48 kHz.
class LoopbackCapture
{
public:
    static constexpr double sampleRate = 48000.0;
    using Callback = std::function<void (const float* interleavedStereo, int frames)>;

    static std::unique_ptr<LoopbackCapture> create();

    // Call just before opening the plugin's web view. On Windows this lets capture pick out
    // the plugin's own browser, so the rest of the DAW isn't recorded. No effect elsewhere.
    static void browserAboutToOpen();

    virtual ~LoopbackCapture() = default;
    virtual void start (Callback) = 0;
    virtual void stop() = 0;              // no callbacks happen after this returns
    virtual std::string error() = 0;      // empty while everything is fine
};
