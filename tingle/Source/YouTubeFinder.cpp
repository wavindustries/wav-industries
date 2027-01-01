#include "YouTubeFinder.h"

YouTubeFinder::YouTubeFinder() = default;
YouTubeFinder::~YouTubeFinder() { pool.removeAllJobs (true, 12000); }

juce::String YouTubeFinder::randomTerm()
{
    static const juce::StringArray terms {
        "tapping", "scratching", "page turning", "rain on window", "soap cutting", "brushing sounds", "keyboard typing",
        "crinkle sounds", "water sounds", "wood sounds", "glass tapping", "slime", "kinetic sand", "fireplace crackling",
        "whisper", "ear to ear", "hair brushing", "crunchy sounds", "writing with pencil", "metal sounds", "foam sounds",
        "mic brushing", "leaves crunching", "bubble wrap", "ceramic sounds", "paper tearing", "ice sounds", "beads",
        "fabric sounds", "old typewriter", "snow walking", "marbles", "cardboard", "sticky sounds", "clock ticking",
        "pottery", "wood carving", "tea making", "no talking", "binaural" };
    return "asmr " + terms[juce::Random::getSystemRandom().nextInt (terms.size())];
}

juce::String YouTubeFinder::searchPageUrl (const juce::String& term, bool creativeCommonsOnly)
{
    auto url = juce::URL ("https://www.youtube.com/results").withParameter ("search_query", term);
    if (creativeCommonsOnly) url = url.withParameter ("sp", "EgIwAQ==");   // YouTube's own "Creative Commons" filter
    return url.toString (true);
}

juce::String YouTubeFinder::decodeEntities (juce::String s)
{
    return s.replace ("&quot;", "\"").replace ("&#39;", "'").replace ("&lt;", "<").replace ("&gt;", ">").replace ("&amp;", "&");
}

std::vector<YouTubeFinder::Video> YouTubeFinder::parse (const juce::String& json, juce::String& error)
{
    std::vector<Video> videos;
    const auto root = juce::JSON::parse (json);
    if (! root.isObject()) { error = "YouTube couldn't be reached. Check your connection and try again."; return videos; }

    if (const auto e = root["error"]; e.isObject())
    {
        const auto message = e["message"].toString();
        const int code = e["code"];
        if (code == 429 || message.containsIgnoreCase ("quota")) error = "Today's YouTube searches are used up. They reset at midnight Pacific time.";
        else if (message.containsIgnoreCase ("API key"))         error = "YouTube didn't accept that API key. Check it and that YouTube Data API v3 is enabled.";
        else                                                     error = "YouTube said: " + message;
        return videos;
    }

    if (const auto* items = root["items"].getArray())
        for (const auto& item : *items)
        {
            const auto id = item["id"]["videoId"].toString();
            if (id.length() == 11 && id.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_"))
                videos.push_back ({ id, decodeEntities (item["snippet"]["title"].toString()),
                                    decodeEntities (item["snippet"]["channelTitle"].toString()) });
        }
    return videos;
}

void YouTubeFinder::deal (const Callback& cb)
{
    const auto i = (size_t) juce::Random::getSystemRandom().nextInt ((int) queue.size());
    const auto video = queue[i];
    queue.erase (queue.begin() + (std::ptrdiff_t) i);
    seen.insert (video.id);
    cb (video, {});
}

void YouTubeFinder::random (const juce::String& key, bool creativeCommonsOnly, Callback cb)
{
    if (busy) return;
    if (creativeCommonsOnly != queueIsCreativeCommons) queue.clear();
    queueIsCreativeCommons = creativeCommonsOnly;

    // After a dozen from one search, move on to another sound.
    if (queue.size() > 38) { deal (cb); return; }

    busy = true;
    pool.addJob ([self = juce::WeakReference<YouTubeFinder> (this), key, creativeCommonsOnly, cb]
    {
        juce::String error;
        std::vector<Video> found;
        auto& rng = juce::Random::getSystemRandom();

        // A random upload window reaches past the same top results; the second try drops it.
        for (int attempt = 0; attempt < 2 && found.empty() && error.isEmpty(); ++attempt)
        {
            auto url = juce::URL ("https://www.googleapis.com/youtube/v3/search")
                           .withParameter ("part", "snippet").withParameter ("type", "video")
                           .withParameter ("videoEmbeddable", "true").withParameter ("maxResults", "50")
                           .withParameter ("q", randomTerm());
            if (creativeCommonsOnly) url = url.withParameter ("videoLicense", "creativeCommon");
            if (attempt == 0)
            {
                const auto before = juce::Time::getCurrentTime() - juce::RelativeTime::days (rng.nextInt (365 * 6));
                url = url.withParameter ("publishedBefore", before.toISO8601 (true).upToFirstOccurrenceOf (".", false, false) + "Z");
            }
            int status = 0;
            auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                     .withExtraHeaders ("X-Goog-Api-Key: " + key)
                                                     .withConnectionTimeoutMs (8000)
                                                     .withStatusCode (&status));
            found = parse (stream != nullptr ? stream->readEntireStreamAsString() : juce::String(), error);
        }
        if (found.empty() && error.isEmpty()) error = "No videos matched that time. Try again.";

        juce::MessageManager::callAsync ([self, found = std::move (found), error, cb]
        {
            if (self == nullptr) return;
            self->busy = false;
            if (error.isNotEmpty()) { cb ({}, error); return; }
            self->queue.clear();
            for (const auto& v : found) if (! self->seen.count (v.id)) self->queue.push_back (v);
            if (self->queue.empty()) { self->seen.clear(); self->queue = found; }
            self->deal (cb);
        });
    });
}
