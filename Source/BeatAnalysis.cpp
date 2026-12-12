#include "BeatAnalysis.h"

namespace BeatAnalysis
{

//==============================================================================
double estimateTempo (const std::vector<float>& onset, double fps, float& confidence)
{
    confidence = 0.0f;
    const int frames = (int) onset.size();

    if (frames < (int) (fps * 4.0))
        return 0.0;

    // L'autocorrélation des attaques, jusqu'à 16 temps à 60 BPM (les écarts longs rendent le tempo précis)
    const int maxLag = juce::jmin (frames - 1, (int) std::ceil (16.0 * fps * 60.0 / 60.0) + 2);
    std::vector<double> acf ((size_t) maxLag + 1, 0.0);

    for (int lag = 0; lag <= maxLag; ++lag)
    {
        double s = 0.0;

        for (int t = 0; t + lag < frames; ++t)
            s += (double) onset[(size_t) t] * onset[(size_t) (t + lag)];

        acf[(size_t) lag] = s / (double) (frames - lag);
    }

    if (acf[0] <= 0.0)
        return 0.0;

    for (auto& v : acf)
        v /= acf[0];

    auto at = [&acf, maxLag] (double lag)
    {
        if (lag < 0.0 || lag >= (double) maxLag)
            return 0.0;

        const int i = (int) lag;
        const double fr = lag - i;
        return acf[(size_t) i] + (acf[(size_t) i + 1] - acf[(size_t) i]) * fr;
    };

    // Chaque tempo de 60 à 200 BPM : l'écart d'un temps et ses multiples, avec une préférence autour de 110 BPM
    double best = -1.0, bestBpm = 0.0, sum = 0.0;
    int count = 0;

    for (double bpm = 60.0; bpm <= 200.0001; bpm += 0.05)
    {
        const double lag = fps * 60.0 / bpm;
        double score = 0.0;

        for (int m = 1; m <= 4; ++m)
            score += at (lag * m) / m;

        const double octaves = std::log2 (bpm / 110.0);
        score *= std::exp (-0.5 * (octaves / 0.7) * (octaves / 0.7));
        sum += score;
        ++count;

        if (score > best)
        {
            best = score;
            bestBpm = bpm;
        }
    }

    const double mean = sum / juce::jmax (1, count);
    confidence = best > 0.0 ? (float) juce::jlimit (0.0, 1.0, (best - mean) / best) : 0.0f;

    // Précision : le sommet exact de chaque écart multiple (1 à 16 temps), entre deux mesures, puis leur moyenne
    {
        const double lag0 = fps * 60.0 / bestBpm;
        double weighted = 0.0, weights = 0.0;

        for (int m = 1; m <= 16; ++m)
        {
            const int centre = (int) std::round (lag0 * m);

            if (centre - 3 < 1 || centre + 3 >= maxLag)
                break;

            int k = centre;

            for (int j = centre - 2; j <= centre + 2; ++j)
                if (acf[(size_t) j] > acf[(size_t) k])
                    k = j;

            const double a = acf[(size_t) k - 1], b = acf[(size_t) k], c = acf[(size_t) k + 1];
            const double den = a - 2.0 * b + c;

            if (b <= 0.0 || den >= 0.0)
                continue;

            const double peak = (double) k + juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / den);
            const double w = m * b;
            weighted += w * peak / m;
            weights += w;
        }

        if (weights > 0.0)
        {
            const double refined = fps * 60.0 / (weighted / weights);

            if (std::abs (refined - bestBpm) < 2.0)
                bestBpm = refined;
        }
    }

    // Les beats sont presque toujours à un tempo rond
    if (std::abs (bestBpm - std::round (bestBpm)) < 0.15)
        bestBpm = std::round (bestBpm);

    return bestBpm;
}

void estimateKey (const std::array<double, 12>& chroma, int& root, bool& minor, float& confidence)
{
    // Profils de Krumhansl et Kessler (à quel point chaque note « appartient » à la tonalité)
    static const double majorProfile[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minorProfile[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    root = -1;
    minor = false;
    confidence = 0.0f;

    double maxValue = 0.0, mean = 0.0;

    for (auto v : chroma)
    {
        maxValue = juce::jmax (maxValue, v);
        mean += v / 12.0;
    }

    if (maxValue <= 0.0)
        return;

    auto correlation = [&chroma, mean] (const double* profile, int r)
    {
        double pm = 0.0;

        for (int i = 0; i < 12; ++i)
            pm += profile[i] / 12.0;

        double num = 0.0, da = 0.0, db = 0.0;

        for (int pc = 0; pc < 12; ++pc)
        {
            const double a = chroma[(size_t) pc] - mean;
            const double b = profile[((pc - r) % 12 + 12) % 12] - pm;
            num += a * b;
            da += a * a;
            db += b * b;
        }

        return da > 0.0 && db > 0.0 ? num / std::sqrt (da * db) : 0.0;
    };

    double best = -2.0;
    int bestRoot = 0;
    bool bestMinor = false;

    for (int r = 0; r < 12; ++r)
    {
        for (int m = 0; m < 2; ++m)
        {
            const double c = correlation (m == 1 ? minorProfile : majorProfile, r);

            if (c > best)
            {
                best = c;
                bestRoot = r;
                bestMinor = m == 1;
            }
        }
    }

    // Un beat sans notes (percussions seules, ou une seule note grave) n'a pas de tonalité claire
    int strong = 0;

    for (auto v : chroma)
        strong += v >= 0.25 * maxValue ? 1 : 0;

    confidence = (float) best;

    if (best >= 0.65 && strong >= 3)
    {
        root = bestRoot;
        minor = bestMinor;
    }
}

//==============================================================================
Result analyse (const juce::File& file, double maxSeconds)
{
    Result r;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return r;

    const double sr = reader->sampleRate;
    const double total = (double) reader->lengthInSamples / sr;
    const double length = juce::jmin (total, maxSeconds);
    const double start = (total - length) * 0.5;
    const int num = (int) (length * sr);

    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), num);
    reader->read (&buffer, 0, num, (juce::int64) (start * sr), true, true);

    // Mono, et deux fois moins d'échantillons si la fréquence le permet (assez précis, deux fois plus rapide)
    const bool halve = sr >= 40000.0;
    const double rate = halve ? sr * 0.5 : sr;
    std::vector<float> x;
    x.reserve ((size_t) num / (halve ? 2 : 1) + 1);
    juce::IIRFilter lp1, lp2;
    lp1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, rate * 0.42, 0.707));
    lp2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, rate * 0.42, 0.707));

    for (int i = 0; i < num; ++i)
    {
        float v = 0.0f;

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            v += buffer.getSample (ch, i);

        v /= (float) buffer.getNumChannels();

        if (halve)
        {
            v = lp2.processSingleSampleRaw (lp1.processSingleSampleRaw (v));

            if ((i & 1) != 0)
                continue;
        }

        x.push_back (v);
    }

    // 1) Les attaques : la montée de l'énergie, bande par bande, toutes les ~12 ms
    {
        constexpr int order = 10, size = 1 << order, hop = 256;
        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), frame ((size_t) size * 2), previous ((size_t) size / 2 + 1, 0.0f);

        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

        const int maxBin = juce::jmin (size / 2, (int) (8000.0 * size / rate));
        const int frames = (int) x.size() > size ? ((int) x.size() - size) / hop : 0;
        std::vector<float> onset ((size_t) frames, 0.0f);

        for (int f = 0; f < frames; ++f)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);

            for (int i = 0; i < size; ++i)
                frame[(size_t) i] = x[(size_t) (f * hop + i)] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (frame.data(), true);
            float flux = 0.0f;

            for (int k = 1; k <= maxBin; ++k)
            {
                const float l = std::log1p (100.0f * frame[(size_t) k]);
                flux += juce::jmax (0.0f, l - previous[(size_t) k]);
                previous[(size_t) k] = l;
            }

            onset[(size_t) f] = f == 0 ? 0.0f : flux;
        }

        // Seulement ce qui dépasse la moyenne autour (±0,25 s)
        const double fps = rate / hop;
        const int half = juce::jmax (1, (int) (0.25 * fps));
        std::vector<float> highPassed ((size_t) frames, 0.0f);

        for (int f = 0; f < frames; ++f)
        {
            double s = 0.0;
            int c = 0;

            for (int k = juce::jmax (0, f - half); k <= juce::jmin (frames - 1, f + half); ++k)
            {
                s += onset[(size_t) k];
                ++c;
            }

            highPassed[(size_t) f] = juce::jmax (0.0f, onset[(size_t) f] - (float) (s / c));
        }

        r.bpm = estimateTempo (highPassed, fps, r.tempoConfidence);
    }

    // 2) Les notes : l'énergie de chaque note (Do à Si) de 60 Hz à 2,1 kHz, sur tout le passage
    {
        constexpr int order = 13, size = 1 << order, hop = size / 2;
        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), frame ((size_t) size * 2);

        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

        std::array<double, 12> chroma {};
        const int lo = juce::jmax (1, (int) (60.0 * size / rate)), hi = juce::jmin (size / 2, (int) (2100.0 * size / rate));
        std::vector<int> pitchClass ((size_t) size / 2 + 1, 0);

        for (int k = lo; k <= hi; ++k)
        {
            const double hz = k * rate / size;
            const int midi = (int) std::round (69.0 + 12.0 * std::log2 (hz / 440.0));
            pitchClass[(size_t) k] = ((midi % 12) + 12) % 12;
        }

        const int frames = (int) x.size() > size ? ((int) x.size() - size) / hop : 0;

        for (int f = 0; f < frames; ++f)
        {
            std::fill (frame.begin(), frame.end(), 0.0f);

            for (int i = 0; i < size; ++i)
                frame[(size_t) i] = x[(size_t) (f * hop + i)] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (frame.data(), true);
            float peak = 0.0f;

            for (int k = lo; k <= hi; ++k)
                peak = juce::jmax (peak, frame[(size_t) k]);

            if (peak <= 1.0e-6f)
                continue;

            // Seulement les pics (les notes), à plus d'un dixième du plus fort de la trame
            for (int k = lo + 1; k < hi; ++k)
            {
                const float m = frame[(size_t) k];

                if (m > frame[(size_t) k - 1] && m >= frame[(size_t) k + 1] && m > 0.1f * peak)
                    chroma[(size_t) pitchClass[(size_t) k]] += std::sqrt (m / peak);
            }
        }

        estimateKey (chroma, r.keyRoot, r.minor, r.keyConfidence);
    }

    r.ok = r.bpm > 0.0;
    return r;
}

} // namespace BeatAnalysis
