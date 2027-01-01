#pragma once
#include <juce_events/juce_events.h>
#include <optional>
#include <set>
#include <vector>

// Picks random ASMR videos with the official YouTube Data API. One search returns up to
// 50 videos, which are then dealt out one per click to save the daily search allowance.
class YouTubeFinder
{
public:
    struct Video { juce::String id, title, channel; };
    using Callback = std::function<void (std::optional<Video>, juce::String error)>;

    YouTubeFinder();
    ~YouTubeFinder();

    void random (const juce::String& apiKey, bool creativeCommonsOnly, Callback);   // calls back on the message thread

    static juce::String randomTerm();
    static juce::String searchPageUrl (const juce::String& term, bool creativeCommonsOnly);
    static std::vector<Video> parse (const juce::String& json, juce::String& error);
    static juce::String decodeEntities (juce::String);

private:
    void deal (const Callback&);
    std::vector<Video> queue;
    std::set<juce::String> seen;
    bool queueIsCreativeCommons = true;
    std::atomic<bool> busy { false };
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Tingle search") };
    JUCE_DECLARE_WEAK_REFERENCEABLE (YouTubeFinder)
};
