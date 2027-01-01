// Linux: records the default output's monitor through PulseAudio (or PipeWire's Pulse service).
#include "LoopbackCapture.h"
#include <atomic>
#include <cstdint>
#include <dlfcn.h>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
    struct SampleSpec { int format; uint32_t rate; uint8_t channels; };
    struct BufferAttr { uint32_t maxlength, tlength, prebuf, minreq, fragsize; };
    using NewFn  = void* (*) (const char*, const char*, int, const char*, const char*, const SampleSpec*, const void*, const BufferAttr*, int*);
    using ReadFn = int (*) (void*, void*, size_t, int*);
    using FreeFn = void (*) (void*);

    class PulseCapture final : public LoopbackCapture
    {
    public:
        ~PulseCapture() override { stop(); }

        void start (Callback cb) override
        {
            stop();
            setError ({});
            running = true;
            thread = std::thread ([this, cb = std::move (cb)] { run (cb); });
        }

        void stop() override
        {
            running = false;
            if (thread.joinable()) thread.join();
        }

        std::string error() override { std::lock_guard l (lock); return message; }

    private:
        void setError (std::string s) { std::lock_guard l (lock); message = std::move (s); }

        void run (const Callback& cb)
        {
            auto* lib = dlopen ("libpulse-simple.so.0", RTLD_NOW);
            auto open = lib ? (NewFn) dlsym (lib, "pa_simple_new") : nullptr;
            auto read = lib ? (ReadFn) dlsym (lib, "pa_simple_read") : nullptr;
            auto close = lib ? (FreeFn) dlsym (lib, "pa_simple_free") : nullptr;
            if (! open || ! read || ! close) { setError ("PulseAudio or PipeWire is needed to record computer audio."); return; }

            constexpr int frames = 480;
            std::vector<float> buffer (frames * 2);
            const auto bytes = (uint32_t) (buffer.size() * sizeof (float));
            const SampleSpec spec { 5 /* float32le */, (uint32_t) sampleRate, 2 };
            const BufferAttr attr { ~0u, ~0u, ~0u, ~0u, bytes };
            int err = 0;
            auto* s = open (nullptr, "Tingle", 2 /* record */, "@DEFAULT_MONITOR@", "Sampling", &spec, nullptr, &attr, &err);
            if (s == nullptr) { setError ("Couldn't open the computer's audio output for recording."); return; }

            while (running)
            {
                if (read (s, buffer.data(), bytes, &err) < 0) { setError ("Recording computer audio stopped unexpectedly."); break; }
                if (running) cb (buffer.data(), frames);
            }
            close (s);
        }

        std::atomic<bool> running { false };
        std::thread thread;
        std::mutex lock;
        std::string message;
    };
}

std::unique_ptr<LoopbackCapture> LoopbackCapture::create() { return std::make_unique<PulseCapture>(); }
void LoopbackCapture::browserAboutToOpen() {}
