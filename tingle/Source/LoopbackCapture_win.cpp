// Windows: records only the plugin's own web player where the system supports it
// (Windows 10 version 2004 and later), otherwise everything on the default output.
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef _WIN32_WINNT
 #define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include "LoopbackCapture.h"
#include <atomic>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    // Same layout as AUDIOCLIENT_ACTIVATION_PARAMS, which older SDKs don't include.
    struct LoopbackActivation { int type; DWORD processId; int mode; };
    constexpr int processLoopbackType = 1, includeProcessTree = 0;

    std::mutex browserLock;
    std::set<DWORD> otherBrowsers;
    DWORD ourBrowser = 0;

    std::set<DWORD> childBrowsers()
    {
        std::set<DWORD> found;
        const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return found;
        PROCESSENTRY32W e {};
        e.dwSize = sizeof (e);
        for (BOOL ok = Process32FirstW (snap, &e); ok; ok = Process32NextW (snap, &e))
            if (e.th32ParentProcessID == GetCurrentProcessId() && _wcsicmp (e.szExeFile, L"msedgewebview2.exe") == 0)
                found.insert (e.th32ProcessID);
        CloseHandle (snap);
        return found;
    }

    DWORD findOurBrowser()
    {
        std::lock_guard<std::mutex> l (browserLock);
        const auto now = childBrowsers();
        if (now.count (ourBrowser)) return ourBrowser;
        ourBrowser = 0;
        for (auto id : now) if (! otherBrowsers.count (id)) { ourBrowser = id; break; }
        return ourBrowser;
    }

    class ActivationHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
    {
    public:
        ActivationHandler() : done (CreateEventW (nullptr, TRUE, FALSE, nullptr)) {}

        HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
        {
            if (id == __uuidof (IUnknown) || id == __uuidof (IActivateAudioInterfaceCompletionHandler))
                *out = static_cast<IActivateAudioInterfaceCompletionHandler*> (this);
            else if (id == __uuidof (IAgileObject))
                *out = static_cast<IAgileObject*> (this);
            else { *out = nullptr; return E_NOINTERFACE; }
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override  { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override { const auto n = --refs; if (n == 0) delete this; return n; }

        HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation* op) override
        {
            IUnknown* unknown = nullptr;
            HRESULT activated = E_FAIL;
            if (SUCCEEDED (op->GetActivateResult (&activated, &unknown)) && SUCCEEDED (activated) && unknown != nullptr)
                unknown->QueryInterface (__uuidof (IAudioClient), reinterpret_cast<void**> (&client));
            if (unknown != nullptr) unknown->Release();
            SetEvent (done);
            return S_OK;
        }

        IAudioClient* takeClient (DWORD timeoutMs)
        {
            if (WaitForSingleObject (done, timeoutMs) != WAIT_OBJECT_0) return nullptr;
            return std::exchange (client, nullptr);
        }

    private:
        ~ActivationHandler() { if (client != nullptr) client->Release(); CloseHandle (done); }
        std::atomic<ULONG> refs { 1 };
        HANDLE done;
        IAudioClient* client = nullptr;
    };

    class WasapiCapture final : public LoopbackCapture
    {
    public:
        ~WasapiCapture() override { stop(); }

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

        std::string error() override { std::lock_guard<std::mutex> l (lock); return message; }

    private:
        void setError (std::string s) { std::lock_guard<std::mutex> l (lock); message = std::move (s); }

        static WAVEFORMATEX format()
        {
            WAVEFORMATEX f {};
            f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            f.nChannels = 2;
            f.nSamplesPerSec = (DWORD) sampleRate;
            f.wBitsPerSample = 32;
            f.nBlockAlign = 8;
            f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
            return f;
        }

        static IAudioCaptureClient* initialise (IAudioClient* client)
        {
            auto f = format();
            const DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | 0x80000000u /* AUTOCONVERTPCM */ | 0x08000000u /* SRC_DEFAULT_QUALITY */;
            if (FAILED (client->Initialize (AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, &f, nullptr))) return nullptr;
            IAudioCaptureClient* capture = nullptr;
            if (FAILED (client->GetService (__uuidof (IAudioCaptureClient), reinterpret_cast<void**> (&capture)))) return nullptr;
            if (FAILED (client->Start())) { capture->Release(); return nullptr; }
            return capture;
        }

        static IAudioClient* openProcess (DWORD processId)
        {
            LoopbackActivation params { processLoopbackType, processId, includeProcessTree };
            PROPVARIANT pv {};
            pv.vt = VT_BLOB;
            pv.blob.cbSize = sizeof (params);
            pv.blob.pBlobData = reinterpret_cast<BYTE*> (&params);

            auto* handler = new ActivationHandler();
            IActivateAudioInterfaceAsyncOperation* op = nullptr;
            IAudioClient* client = nullptr;
            if (SUCCEEDED (ActivateAudioInterfaceAsync (L"VAD\\Process_Loopback", __uuidof (IAudioClient), &pv, handler, &op)))
                client = handler->takeClient (3000);
            if (op != nullptr) op->Release();
            handler->Release();
            return client;
        }

        static IAudioClient* openDefaultOutput()
        {
            IMMDeviceEnumerator* devices = nullptr;
            IMMDevice* device = nullptr;
            IAudioClient* client = nullptr;
            if (SUCCEEDED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), reinterpret_cast<void**> (&devices))))
            {
                if (SUCCEEDED (devices->GetDefaultAudioEndpoint (eRender, eConsole, &device)))
                {
                    device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**> (&client));
                    device->Release();
                }
                devices->Release();
            }
            return client;
        }

        void run (const Callback& cb)
        {
            const bool com = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));
            IAudioClient* client = nullptr;
            IAudioCaptureClient* capture = nullptr;

            if (const auto browser = findOurBrowser())
                if ((client = openProcess (browser)) != nullptr && (capture = initialise (client)) == nullptr)
                    { client->Release(); client = nullptr; }

            if (capture == nullptr)
                if ((client = openDefaultOutput()) != nullptr)
                    capture = initialise (client);

            if (capture == nullptr) setError ("Windows wouldn't open the audio output for recording.");
            else
            {
                std::vector<float> silence;
                while (running)
                {
                    Sleep (5);
                    UINT32 packet = 0;
                    HRESULT hr = S_OK;
                    while (running && SUCCEEDED (hr = capture->GetNextPacketSize (&packet)) && packet > 0)
                    {
                        BYTE* data = nullptr;
                        UINT32 frames = 0;
                        DWORD flags = 0;
                        if (FAILED (hr = capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr))) break;
                        if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                        {
                            silence.assign ((size_t) frames * 2, 0.0f);
                            cb (silence.data(), (int) frames);
                        }
                        else cb (reinterpret_cast<const float*> (data), (int) frames);
                        capture->ReleaseBuffer (frames);
                    }
                    if (running && FAILED (hr)) { setError ("The audio output changed while recording."); break; }
                }
                client->Stop();
                capture->Release();
            }
            if (client != nullptr) client->Release();
            if (com) CoUninitialize();
        }

        std::atomic<bool> running { false };
        std::thread thread;
        std::mutex lock;
        std::string message;
    };
}

std::unique_ptr<LoopbackCapture> LoopbackCapture::create() { return std::make_unique<WasapiCapture>(); }

void LoopbackCapture::browserAboutToOpen()
{
    std::lock_guard<std::mutex> l (browserLock);
    const auto now = childBrowsers();
    if (ourBrowser != 0 && now.count (ourBrowser)) return;   // already open, and shared between instances
    ourBrowser = 0;
    otherBrowsers = now;
}
