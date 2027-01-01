// macOS 13+: records system audio with ScreenCaptureKit. The system asks for
// "Screen & System Audio Recording" permission for the app hosting the plugin.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "LoopbackCapture.h"
#include <algorithm>
#include <mutex>
#include <vector>

// Shared with ScreenCaptureKit's queues, so it outlives the C++ object if a callback is late.
struct TingleCaptureState
{
    std::mutex lock;
    LoopbackCapture::Callback callback;   // empty when stopped
    std::string error;
    bool cancelled = false;
    void fail (std::string s) { std::lock_guard<std::mutex> l (lock); error = std::move (s); }
};

API_AVAILABLE(macos(13.0))
@interface TingleStreamOutput : NSObject <SCStreamOutput, SCStreamDelegate>
{
@public
    std::shared_ptr<TingleCaptureState> state;
    std::vector<float> scratch;
}
@end

@implementation TingleStreamOutput
- (void) stream: (SCStream*) stream didOutputSampleBuffer: (CMSampleBufferRef) sb ofType: (SCStreamOutputType) type
{
    if (type != SCStreamOutputTypeAudio || ! CMSampleBufferDataIsReady (sb)) return;
    const auto frames = (int) CMSampleBufferGetNumSamples (sb);
    if (frames <= 0) return;

    size_t needed = 0;
    CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer (sb, &needed, nullptr, 0, nullptr, nullptr, 0, nullptr);
    if (needed == 0) return;
    std::vector<char> storage (needed);
    auto* list = reinterpret_cast<AudioBufferList*> (storage.data());
    CMBlockBufferRef block = nullptr;
    if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer (sb, nullptr, list, needed, nullptr, nullptr,
                                                                 kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment, &block) != noErr)
        return;

    scratch.assign ((size_t) frames * 2, 0.0f);
    if (list->mNumberBuffers >= 2)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto* d = static_cast<const float*> (list->mBuffers[ch].mData);
            const int n = std::min (frames, (int) (list->mBuffers[ch].mDataByteSize / sizeof (float)));
            for (int i = 0; d != nullptr && i < n; ++i) scratch[(size_t) (i * 2 + ch)] = d[i];
        }
    }
    else if (list->mNumberBuffers == 1)
    {
        const auto* d = static_cast<const float*> (list->mBuffers[0].mData);
        const int chans = std::max (1, (int) list->mBuffers[0].mNumberChannels);
        const int n = std::min (frames, (int) (list->mBuffers[0].mDataByteSize / sizeof (float)) / chans);
        for (int i = 0; d != nullptr && i < n; ++i)
        {
            scratch[(size_t) i * 2] = d[i * chans];
            scratch[(size_t) i * 2 + 1] = d[i * chans + (chans > 1 ? 1 : 0)];
        }
    }

    {
        std::lock_guard<std::mutex> l (state->lock);
        if (state->callback) state->callback (scratch.data(), frames);
    }
    if (block != nullptr) CFRelease (block);
}

- (void) stream: (SCStream*) stream didStopWithError: (NSError*) error
{
    state->fail ("macOS stopped the recording: " + std::string (error.localizedDescription.UTF8String));
}
@end

namespace
{
    class MacCapture final : public LoopbackCapture
    {
    public:
        ~MacCapture() override { stop(); }

        void start (Callback cb) override
        {
            stop();
            state = std::make_shared<TingleCaptureState>();
            if (@available (macOS 13.0, *)) begin (std::move (cb));
            else state->fail ("Recording computer audio needs macOS 13 or later. Use Plugin input instead.");
        }

        void stop() override
        {
            if (state == nullptr) return;
            {
                std::lock_guard<std::mutex> l (state->lock);
                state->callback = nullptr;
                state->cancelled = true;
            }
            if (@available (macOS 13.0, *))
            {
                SCStream* s = nil;
                id output = nil;
                @synchronized (holder) { s = holder[@"stream"]; output = holder[@"output"]; [holder removeAllObjects]; }
                [s stopCaptureWithCompletionHandler: ^(NSError*) { (void) output; }];   // keeps output alive until it has stopped
            }
        }

        std::string error() override
        {
            if (state == nullptr) return {};
            std::lock_guard<std::mutex> l (state->lock);
            return state->error;
        }

    private:
        void begin (Callback cb) API_AVAILABLE (macos (13.0))
        {
            if (! CGPreflightScreenCaptureAccess() && ! CGRequestScreenCaptureAccess())
            {
                state->fail ("Allow your DAW under System Settings > Privacy & Security > Screen & System Audio Recording, then restart it.");
                return;
            }

            { std::lock_guard<std::mutex> l (state->lock); state->callback = std::move (cb); }
            auto st = state;
            NSMutableDictionary* h = holder;

            [SCShareableContent getShareableContentWithCompletionHandler: ^(SCShareableContent* content, NSError* error)
            {
                if (error != nil || content.displays.count == 0)
                {
                    st->fail ("macOS didn't allow recording computer audio. Check Privacy & Security > Screen & System Audio Recording.");
                    return;
                }

                SCContentFilter* filter = [[SCContentFilter alloc] initWithDisplay: content.displays.firstObject
                                                            excludingApplications: @[]
                                                                 exceptingWindows: @[]];
                SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
                config.capturesAudio = YES;
                config.excludesCurrentProcessAudio = NO;   // the web player belongs to this process
                config.sampleRate = (NSInteger) LoopbackCapture::sampleRate;
                config.channelCount = 2;
                config.width = 2;                          // a picture is compulsory, so make it tiny and slow
                config.height = 2;
                config.minimumFrameInterval = CMTimeMake (1, 1);

                TingleStreamOutput* output = [[TingleStreamOutput alloc] init];
                output->state = st;
                SCStream* stream = [[SCStream alloc] initWithFilter: filter configuration: config delegate: output];
                NSError* addError = nil;
                dispatch_queue_t queue = dispatch_queue_create ("com.wavindustries.tingle.capture", DISPATCH_QUEUE_SERIAL);
                if (! [stream addStreamOutput: output type: SCStreamOutputTypeAudio sampleHandlerQueue: queue error: &addError])
                {
                    st->fail ("Couldn't start recording computer audio.");
                    return;
                }

                @synchronized (h)
                {
                    std::unique_lock<std::mutex> l (st->lock);
                    if (st->cancelled) return;
                    l.unlock();
                    h[@"stream"] = stream;
                    h[@"output"] = output;   // the stream doesn't keep its output alive
                }

                [stream startCaptureWithCompletionHandler: ^(NSError* startError)
                {
                    if (startError != nil)
                        st->fail ("Couldn't start recording: " + std::string (startError.localizedDescription.UTF8String));
                }];
            }];
        }

        std::shared_ptr<TingleCaptureState> state;
        NSMutableDictionary* holder = [NSMutableDictionary dictionary];
    };
}

std::unique_ptr<LoopbackCapture> LoopbackCapture::create() { return std::make_unique<MacCapture>(); }
void LoopbackCapture::browserAboutToOpen() {}
