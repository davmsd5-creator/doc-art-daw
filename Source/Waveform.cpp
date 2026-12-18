#include "Waveform.h"

namespace Waveform
{
//==============================================================================
struct Cache::Entry
{
    juce::File file;
    juce::Time modified;
    juce::int64 size = 0;
    juce::uint32 lastCheck = 0;
    std::shared_ptr<Peaks> peaks;

    // Pour le zoom très fort : un lecteur ouvert et le dernier morceau lu (on le réutilise tant qu'on ne bouge pas)
    juce::CriticalSection readLock;
    std::unique_ptr<juce::AudioFormatReader> reader;
    juce::int64 cachedStart = -1;
    juce::AudioBuffer<float> cached;
};

//==============================================================================
struct BuildJob  : public juce::ThreadPoolJob
{
    BuildJob (Cache& c, juce::File f, std::shared_ptr<Peaks> p)
        : juce::ThreadPoolJob ("Formes d'onde"), cache (c), file (std::move (f)), peaks (std::move (p)) {}

    JobStatus runJob() override
    {
        std::unique_ptr<juce::AudioFormatReader> reader (cache.formats.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        {
            peaks->failed = true;
            return jobHasFinished;
        }

        const int channels = (int) juce::jmin ((unsigned int) 8, reader->numChannels);
        const auto length = reader->lengthInSamples;
        const int bin = Peaks::baseBin;
        const auto numBins = (size_t) ((length + bin - 1) / bin);

        peaks->sampleRate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
        peaks->length = length;
        peaks->numChannels = channels;

        std::vector<std::vector<std::vector<Peaks::MinMax>>> levels ((size_t) Peaks::numLevels);
        levels[0].assign ((size_t) channels, std::vector<Peaks::MinMax> (numBins));

        // Finesse 0 : le plus bas et le plus haut de chaque case de 64 échantillons, canal par canal
        constexpr int blockSize = 64 * 1024;
        juce::AudioBuffer<float> block (channels, blockSize);

        for (juce::int64 pos = 0; pos < length; pos += blockSize)
        {
            if (shouldExit())
                return jobHasFinished;

            const int num = (int) juce::jmin ((juce::int64) blockSize, length - pos);
            block.clear();
            reader->read (&block, 0, num, pos, true, channels > 1);

            for (int ch = 0; ch < channels; ++ch)
            {
                const float* data = block.getReadPointer (ch);
                auto& out = levels[0][(size_t) ch];

                for (int i = 0; i < num; i += bin)
                {
                    const int n = juce::jmin (bin, num - i);
                    auto range = juce::FloatVectorOperations::findMinAndMax (data + i, n);
                    out[(size_t) ((pos + i) / bin)] = { range.getStart(), range.getEnd() };
                }
            }
        }

        // Les finesses suivantes : 4 cases de la précédente en une
        for (int level = 1; level < Peaks::numLevels; ++level)
        {
            auto& previous = levels[(size_t) level - 1];
            auto& current = levels[(size_t) level];
            current.resize ((size_t) channels);

            for (int ch = 0; ch < channels; ++ch)
            {
                const auto& src = previous[(size_t) ch];
                auto& dst = current[(size_t) ch];
                dst.resize ((src.size() + 3) / 4);

                for (size_t i = 0; i < dst.size(); ++i)
                {
                    Peaks::MinMax m { 1.0e9f, -1.0e9f };

                    for (size_t k = i * 4; k < juce::jmin (src.size(), i * 4 + 4); ++k)
                    {
                        m.min = juce::jmin (m.min, src[k].min);
                        m.max = juce::jmax (m.max, src[k].max);
                    }

                    dst[i] = m;
                }
            }
        }

        peaks->levels = std::move (levels);
        peaks->ready = true;

        juce::MessageManager::callAsync ([] { Cache::get().sendChangeMessage(); });
        return jobHasFinished;
    }

    Cache& cache;
    juce::File file;
    std::shared_ptr<Peaks> peaks;
};

//==============================================================================
Cache& Cache::get()
{
    static Cache cache;
    return cache;
}

Cache::Cache()
{
    formats.registerBasicFormats();
}

Cache::~Cache()
{
    pool.removeAllJobs (true, 4000);
}

std::shared_ptr<Cache::Entry> Cache::entryFor (const juce::File& file)
{
    const juce::ScopedLock sl (lock);
    auto& e = entries[file.getFullPathName()];
    const auto now = juce::Time::getMillisecondCounter();

    // Le fichier a-t-il changé (un fichier réécrit au même nom) ? On regarde au plus une fois par seconde
    if (e != nullptr && now - e->lastCheck > 1000)
    {
        e->lastCheck = now;

        if (file.getLastModificationTime() != e->modified || file.getSize() != e->size)
            e.reset();
    }

    if (e == nullptr)
    {
        e = std::make_shared<Entry>();
        e->file = file;
        e->modified = file.getLastModificationTime();
        e->size = file.getSize();
        e->lastCheck = now;
        e->peaks = std::make_shared<Peaks>();

        if (file.existsAsFile())
            pool.addJob (new BuildJob (*this, file, e->peaks), true);
        else
            e->peaks->failed = true;
    }

    return e;
}

std::shared_ptr<Peaks> Cache::getPeaks (const juce::File& file)
{
    return entryFor (file)->peaks;
}

bool Cache::readSamples (const juce::File& file, juce::int64 start, int num, juce::AudioBuffer<float>& dest)
{
    auto e = entryFor (file);
    const juce::ScopedLock sl (e->readLock);

    if (e->reader == nullptr)
        e->reader.reset (formats.createReaderFor (file));

    if (e->reader == nullptr || num <= 0)
        return false;

    const int channels = (int) juce::jmin ((unsigned int) 8, e->reader->numChannels);

    // Déjà lu (on ne bouge pas, ou on joue sans changer le zoom) : pas besoin de relire le disque
    if (e->cachedStart >= 0 && start >= e->cachedStart && start + num <= e->cachedStart + e->cached.getNumSamples())
    {
        dest.setSize (channels, num, false, false, true);

        for (int ch = 0; ch < channels; ++ch)
            dest.copyFrom (ch, 0, e->cached, ch, (int) (start - e->cachedStart), num);

        return true;
    }

    // On lit un peu plus large, pour pouvoir faire défiler sans relire
    const juce::int64 margin = num / 2;
    const auto readStart = juce::jmax ((juce::int64) 0, start - margin);
    const int readNum = (int) (num + (start - readStart) + margin);
    e->cached.setSize (channels, readNum, false, false, true);
    e->cached.clear();
    e->reader->read (&e->cached, 0, readNum, readStart, true, channels > 1);
    e->cachedStart = readStart;

    dest.setSize (channels, num, false, false, true);

    for (int ch = 0; ch < channels; ++ch)
        dest.copyFrom (ch, 0, e->cached, ch, (int) (start - readStart), num);

    return true;
}

bool Cache::waitUntilReady (const juce::File& file, int timeoutMs)
{
    auto p = getPeaks (file);
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (! p->ready && ! p->failed && juce::Time::getMillisecondCounter() < end)
        juce::Thread::sleep (5);

    return p->ready;
}

//==============================================================================
juce::Colour defaultColour()
{
    return juce::Colour (0xff4f9dff);
}

std::vector<Peaks::MinMax> columns (const Request& r, int numColumns)
{
    std::vector<Peaks::MinMax> out;
    auto peaks = Cache::get().getPeaks (r.file);

    if (peaks == nullptr || ! peaks->ready || numColumns <= 0 || r.sourceEnd <= r.sourceStart)
        return out;

    const double sr = peaks->sampleRate;
    const double s0 = r.sourceStart * sr;
    const double spp = (r.sourceEnd - r.sourceStart) * sr / numColumns;     // échantillons par pixel
    const float scale = r.gain * r.verticalZoom;
    out.resize ((size_t) numColumns);

    // Zoom fort : les vrais échantillons du fichier
    if (spp < (double) Peaks::baseBin)
    {
        const auto first = (juce::int64) std::floor (s0);
        const auto last = (juce::int64) std::ceil (s0 + spp * numColumns) + 1;
        const auto from = juce::jlimit ((juce::int64) 0, peaks->length, first);
        const auto to = juce::jlimit ((juce::int64) 0, peaks->length, last);
        juce::AudioBuffer<float> samples;

        if (to <= from || ! Cache::get().readSamples (r.file, from, (int) (to - from), samples))
            return out;

        for (int c = 0; c < numColumns; ++c)
        {
            auto a = (juce::int64) std::floor (s0 + spp * c) - from;
            auto b = (juce::int64) std::ceil (s0 + spp * (c + 1)) - from;
            a = juce::jlimit ((juce::int64) 0, (juce::int64) samples.getNumSamples(), a);
            b = juce::jlimit (a, (juce::int64) samples.getNumSamples(), juce::jmax (b, a + 1));

            Peaks::MinMax m { 1.0e9f, -1.0e9f };

            for (int ch = 0; ch < samples.getNumChannels(); ++ch)
            {
                if (b <= a)
                    break;

                auto range = juce::FloatVectorOperations::findMinAndMax (samples.getReadPointer (ch) + a, (int) (b - a));
                m.min = juce::jmin (m.min, range.getStart());
                m.max = juce::jmax (m.max, range.getEnd());
            }

            if (m.min > m.max)
                m = {};

            out[(size_t) c] = { m.min * scale, m.max * scale };
        }

        return out;
    }

    // Sinon : les crêtes, à la finesse qui donne au moins deux cases par pixel
    int level = 0;

    while (level + 1 < Peaks::numLevels && Peaks::binSize (level + 1) * 2 <= spp)
        ++level;

    const double bin = (double) Peaks::binSize (level);
    const auto& lv = peaks->levels[(size_t) level];

    for (int c = 0; c < numColumns; ++c)
    {
        const auto a = (juce::int64) std::floor ((s0 + spp * c) / bin);
        const auto b = juce::jmax (a + 1, (juce::int64) std::ceil ((s0 + spp * (c + 1)) / bin));
        Peaks::MinMax m { 1.0e9f, -1.0e9f };

        for (auto& channel : lv)
            for (auto i = juce::jmax ((juce::int64) 0, a); i < juce::jmin ((juce::int64) channel.size(), b); ++i)
            {
                m.min = juce::jmin (m.min, channel[(size_t) i].min);
                m.max = juce::jmax (m.max, channel[(size_t) i].max);
            }

        if (m.min > m.max)
            m = {};

        out[(size_t) c] = { m.min * scale, m.max * scale };
    }

    return out;
}

bool draw (juce::Graphics& g, juce::Rectangle<float> area, const Request& r)
{
    auto peaks = Cache::get().getPeaks (r.file);

    if (peaks == nullptr || ! peaks->ready || area.getWidth() < 1.0f || area.getHeight() < 2.0f)
        return false;

    const float cy = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    auto toY = [cy, half] (float v) { return cy - juce::jlimit (-1.0f, 1.0f, v) * half; };

    // La ligne du milieu
    g.setColour (r.colour.withAlpha (0.28f));
    g.fillRect (area.getX(), cy - 0.5f, area.getWidth(), 1.0f);

    const double sr = peaks->sampleRate;
    const double pixelsPerSample = area.getWidth() / ((r.sourceEnd - r.sourceStart) * sr);

    // Zoom extrême (les échantillons sont à plus d'un pixel l'un de l'autre) : une vraie courbe qui passe par chaque échantillon
    if (pixelsPerSample > 1.0)
    {
        const auto first = juce::jmax ((juce::int64) 0, (juce::int64) std::floor (r.sourceStart * sr) - 1);
        const auto last = juce::jmin (peaks->length, (juce::int64) std::ceil (r.sourceEnd * sr) + 2);
        juce::AudioBuffer<float> samples;

        if (last <= first || ! Cache::get().readSamples (r.file, first, (int) (last - first), samples))
            return true;

        const float scale = r.gain * r.verticalZoom / (float) juce::jmax (1, samples.getNumChannels());
        juce::Path line, body;

        for (int i = 0; i < samples.getNumSamples(); ++i)
        {
            float v = 0.0f;

            for (int ch = 0; ch < samples.getNumChannels(); ++ch)
                v += samples.getSample (ch, i);

            const float x = area.getX() + (float) (((double) (first + i) / sr - r.sourceStart) * sr * pixelsPerSample);
            const float y = toY (v * scale);

            if (i == 0) { line.startNewSubPath (x, y); body.startNewSubPath (x, cy); }
            line.lineTo (x, y);
            body.lineTo (x, y);

            if (i == samples.getNumSamples() - 1)
                body.lineTo (x, cy);
        }

        body.closeSubPath();
        g.saveState();
        g.reduceClipRegion (area.toNearestInt());
        g.setColour (r.colour.withAlpha (0.35f));
        g.fillPath (body);
        g.setColour (r.colour);
        g.strokePath (line, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Assez de place : on montre chaque échantillon
        if (pixelsPerSample > 8.0)
            for (int i = 0; i < samples.getNumSamples(); ++i)
            {
                float v = 0.0f;

                for (int ch = 0; ch < samples.getNumChannels(); ++ch)
                    v += samples.getSample (ch, i);

                const float x = area.getX() + (float) (((double) (first + i) / sr - r.sourceStart) * sr * pixelsPerSample);
                g.fillEllipse (x - 2.0f, toY (v * scale) - 2.0f, 4.0f, 4.0f);
            }

        g.restoreState();
        return true;
    }

    // Une colonne par pixel : le plus haut et le plus bas, reliés en une seule forme pleine, centrée
    const int n = juce::jmax (1, (int) std::ceil (area.getWidth()));
    const auto cols = columns (r, n);

    if (cols.empty())
        return false;

    juce::Path shape;
    const float x0 = area.getX();

    for (int c = 0; c < n; ++c)
    {
        float top = toY (cols[(size_t) c].max), bottom = toY (cols[(size_t) c].min);

        if (bottom - top < 1.0f)
        {
            const float mid = (top + bottom) * 0.5f;
            top = mid - 0.5f;
            bottom = mid + 0.5f;
        }

        if (c == 0)
            shape.startNewSubPath (x0 + (float) c + 0.5f, top);
        else
            shape.lineTo (x0 + (float) c + 0.5f, top);
    }

    for (int c = n; --c >= 0;)
    {
        float top = toY (cols[(size_t) c].max), bottom = toY (cols[(size_t) c].min);

        if (bottom - top < 1.0f)
            bottom = (top + bottom) * 0.5f + 0.5f;

        shape.lineTo (x0 + (float) c + 0.5f, bottom);
    }

    shape.closeSubPath();
    g.setColour (r.colour.withAlpha (0.92f));
    g.fillPath (shape);
    return true;
}
}
