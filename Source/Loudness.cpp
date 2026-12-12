#include "Loudness.h"

namespace Loudness
{

namespace
{
    constexpr double absoluteGate = -70.0;

    inline double toLufs (double meanSquare)
    {
        return meanSquare > 1.0e-15 ? -0.691 + 10.0 * std::log10 (meanSquare) : -100.0;
    }

    inline double fromLufs (double lufs)
    {
        return std::pow (10.0, (lufs + 0.691) / 10.0);
    }

    /** Les coefficients de l'interpolation x4 : pour les points à 1/4, 2/4 et 3/4 entre deux échantillons. */
    struct Taps
    {
        static constexpr int n = 2 * TruePeakDetector::halfTaps;
        float w[3][n];

        Taps()
        {
            constexpr double beta = 6.5;
            const double i0Beta = bessel0 (beta);

            for (int p = 0; p < 3; ++p)
            {
                const double frac = (p + 1) / 4.0;
                double sum = 0.0;

                for (int k = 0; k < n; ++k)
                {
                    const int j = k - TruePeakDetector::halfTaps + 1;      // de -7 à 8
                    const double d = j - frac;
                    const double sinc = std::abs (d) < 1.0e-12 ? 1.0 : std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d);
                    const double r = d / (double) TruePeakDetector::halfTaps;
                    const double win = std::abs (r) >= 1.0 ? 0.0 : bessel0 (beta * std::sqrt (1.0 - r * r)) / i0Beta;
                    w[p][k] = (float) (sinc * win);
                    sum += sinc * win;
                }

                for (int k = 0; k < n; ++k)
                    w[p][k] = (float) (w[p][k] / sum);
            }
        }

        static double bessel0 (double x)
        {
            double sum = 1.0, term = 1.0;

            for (int k = 1; k < 40; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;

                if (term < 1.0e-12 * sum)
                    break;
            }

            return sum;
        }
    };

    const Taps& taps()
    {
        static const Taps t;
        return t;
    }

    float percentileOf (std::vector<double> v, double p)
    {
        if (v.empty())
            return 0.0f;

        std::sort (v.begin(), v.end());
        const auto k = (size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::round (p * (double) (v.size() - 1)));
        return (float) v[k];
    }

    juce::String number (float v)
    {
        return juce::String (v, 1).replaceCharacter ('.', ',');
    }
}

//==============================================================================
void KFilter::prepare (double fs)
{
    // 1) Le plateau des aigus (+4 dB au-dessus de 1,7 kHz environ)
    {
        const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double vh = std::pow (10.0, gain / 20.0), vb = std::pow (vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        b[0][0] = (vh + vb * k / q + k * k) / a0;
        b[0][1] = 2.0 * (k * k - vh) / a0;
        b[0][2] = (vh - vb * k / q + k * k) / a0;
        a[0][0] = 1.0;
        a[0][1] = 2.0 * (k * k - 1.0) / a0;
        a[0][2] = (1.0 - k / q + k * k) / a0;
    }

    // 2) Le coupe-bas (RLB, vers 38 Hz)
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double a0 = 1.0 + k / q + k * k;
        b[1][0] = 1.0;
        b[1][1] = -2.0;
        b[1][2] = 1.0;
        a[1][0] = 1.0;
        a[1][1] = 2.0 * (k * k - 1.0) / a0;
        a[1][2] = (1.0 - k / q + k * k) / a0;
    }

    reset();
}

void KFilter::reset()
{
    for (auto& s : z)
        s[0] = s[1] = 0.0;
}

//==============================================================================
void TruePeakDetector::reset()
{
    std::fill (std::begin (history), std::end (history), 0.0f);
    pos = 0;
}

float TruePeakDetector::push (float x) noexcept
{
    constexpr int n = 2 * halfTaps;

    // Les n derniers échantillons, du plus ancien au plus récent : chaque échantillon est écrit deux fois,
    // à pos et à pos + n, pour qu'ils se suivent toujours en mémoire
    history[pos] = history[pos + n] = x;
    pos = (pos + 1) % n;
    const float* window = history + pos;

    // L'intervalle entre window[halfTaps - 1] et window[halfTaps]
    float peak = juce::jmax (std::abs (window[halfTaps - 1]), std::abs (window[halfTaps]));
    const auto& t = taps();

    for (int p = 0; p < 3; ++p)
    {
        float v = 0.0f;

        for (int k = 0; k < n; ++k)
            v += window[k] * t.w[p][k];

        peak = juce::jmax (peak, std::abs (v));
    }

    return peak;
}

//==============================================================================
void Meter::prepare (double sampleRate)
{
    stepLength = juce::jmax (1, juce::roundToInt (0.1 * sampleRate));

    for (auto& f : filters)
        f.prepare (sampleRate);

    reset();
}

void Meter::reset()
{
    for (auto& f : filters)
        f.reset();

    stepCount = stepsFilled = ringPos = 0;
    stepSum = 0.0;
    std::fill (std::begin (ring), std::end (ring), 0.0);
    std::fill (std::begin (binEnergy), std::end (binEnergy), 0.0);
    std::fill (std::begin (binCount), std::end (binCount), 0);
    momentary = shortTerm = integrated = -100.0f;
}

void Meter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    const int nc = juce::jmin (2, numChannels);

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < nc; ++ch)
        {
            const float y = filters[ch].process (channels[ch][i]);
            stepSum += (double) y * y;
        }

        if (++stepCount >= stepLength)
            endOfStep();
    }
}

void Meter::endOfStep() noexcept
{
    ring[ringPos] = stepSum / (double) stepLength;
    ringPos = (ringPos + 1) % 30;
    stepsFilled = juce::jmin (stepsFilled + 1, 30);
    stepSum = 0.0;
    stepCount = 0;

    auto meanOfLast = [this] (int count)
    {
        double sum = 0.0;

        for (int k = 1; k <= count; ++k)
            sum += ring[(ringPos - k + 30) % 30];

        return sum / (double) count;
    };

    if (stepsFilled < 4)
        return;

    const double block = meanOfLast (4);
    const double blockLufs = toLufs (block);
    momentary = (float) blockLufs;
    shortTerm = (float) toLufs (meanOfLast (stepsFilled));

    if (blockLufs <= absoluteGate)
        return;

    const int bin = juce::jlimit (0, numBins - 1, (int) ((blockLufs - absoluteGate) * 10.0));
    binEnergy[bin] += block;
    ++binCount[bin];

    double total = 0.0;
    int count = 0;

    for (int b = 0; b < numBins; ++b)
    {
        total += binEnergy[b];
        count += binCount[b];
    }

    const double relativeGate = toLufs (total / count) - 10.0;
    double gatedTotal = 0.0;
    int gatedCount = 0;

    for (int b = 0; b < numBins; ++b)
    {
        if (absoluteGate + (b + 0.5) / 10.0 > relativeGate)
        {
            gatedTotal += binEnergy[b];
            gatedCount += binCount[b];
        }
    }

    integrated = gatedCount > 0 ? (float) toLufs (gatedTotal / gatedCount) : -100.0f;
}

//==============================================================================
Analysis analyse (const juce::AudioBuffer<float>& buffer, double sampleRate, bool withTruePeak)
{
    Analysis a;
    const int nc = juce::jmin (2, buffer.getNumChannels());
    const int n = buffer.getNumSamples();

    if (nc == 0 || n <= 0 || sampleRate <= 0.0)
        return a;

    a.seconds = n / sampleRate;
    const int step = juce::jmax (1, juce::roundToInt (0.1 * sampleRate));
    const int numSteps = n / step;
    std::vector<double> steps ((size_t) juce::jmax (0, numSteps), 0.0);

    for (int ch = 0; ch < nc; ++ch)
    {
        KFilter f;
        f.prepare (sampleRate);
        const float* d = buffer.getReadPointer (ch);

        for (int s = 0; s < numSteps; ++s)
        {
            double sum = 0.0;

            for (int i = s * step, end = i + step; i < end; ++i)
            {
                const float y = f.process (d[i]);
                sum += (double) y * y;
            }

            steps[(size_t) s] += sum / (double) step;
        }
    }

    // L'intégrée : blocs de 400 ms tous les 100 ms, puis les deux portes (-70 LUFS, et 10 LU sous la moyenne)
    std::vector<double> blocks;

    for (int s = 0; s + 4 <= numSteps; ++s)
        blocks.push_back ((steps[(size_t) s] + steps[(size_t) s + 1] + steps[(size_t) s + 2] + steps[(size_t) s + 3]) / 4.0);

    auto gatedMean = [] (const std::vector<double>& energies, double gateLufs)
    {
        double sum = 0.0;
        int count = 0;

        for (auto e : energies)
        {
            if (toLufs (e) > gateLufs)
            {
                sum += e;
                ++count;
            }
        }

        return count > 0 ? sum / count : 0.0;
    };

    const double absMean = gatedMean (blocks, absoluteGate);

    if (absMean > 0.0)
    {
        const double relGate = toLufs (absMean) - 10.0;
        a.integrated = (float) toLufs (gatedMean (blocks, juce::jmax (absoluteGate, relGate)));
    }

    // Court terme (3 s) : le passage le plus fort, et la plage de loudness (EBU Tech 3342)
    std::vector<double> shortTerms;
    const int window = juce::jmin (30, numSteps);

    if (window > 0)
    {
        double sum = 0.0;

        for (int s = 0; s < numSteps; ++s)
        {
            sum += steps[(size_t) s];

            if (s >= window)
                sum -= steps[(size_t) (s - window)];

            if (s >= window - 1)
                shortTerms.push_back (juce::jmax (0.0, sum / window));
        }
    }

    std::vector<double> stLoudness;
    double stAbsSum = 0.0;
    int stAbsCount = 0;

    for (auto e : shortTerms)
    {
        const double l = toLufs (e);
        a.shortTermMax = juce::jmax (a.shortTermMax, (float) l);

        if (l > absoluteGate)
        {
            stAbsSum += e;
            ++stAbsCount;
        }
    }

    if (stAbsCount > 0)
    {
        const double relGate = toLufs (stAbsSum / stAbsCount) - 20.0;

        for (auto e : shortTerms)
            if (const double l = toLufs (e); l > absoluteGate && l > relGate)
                stLoudness.push_back (l);

        a.range = juce::jmax (0.0f, percentileOf (stLoudness, 0.95) - percentileOf (stLoudness, 0.10));
    }

    // Les crêtes
    float samplePeak = 0.0f, truePeak = 0.0f;

    for (int ch = 0; ch < nc; ++ch)
    {
        samplePeak = juce::jmax (samplePeak, buffer.getMagnitude (ch, 0, n));

        if (withTruePeak)
        {
            TruePeakDetector det;
            const float* d = buffer.getReadPointer (ch);

            for (int i = 0; i < n; ++i)
                truePeak = juce::jmax (truePeak, det.push (d[i]));

            for (int i = 0; i < 2 * TruePeakDetector::halfTaps; ++i)
                truePeak = juce::jmax (truePeak, det.push (0.0f));
        }
    }

    a.samplePeak = samplePeak > 0.0f ? juce::Decibels::gainToDecibels (samplePeak, -100.0f) : -100.0f;
    a.truePeak = withTruePeak ? (truePeak > 0.0f ? juce::Decibels::gainToDecibels (juce::jmax (truePeak, samplePeak), -100.0f) : -100.0f)
                              : a.samplePeak;
    a.ok = true;
    return a;
}

Analysis analyseFile (const juce::File& file)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return {};

    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> buffer (channels, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, channels > 1);
    return analyse (buffer, reader->sampleRate, true);
}

juce::String lufsText (float v)     { return v > -99.0f ? number (v) + " LUFS" : juce::String ("-"); }
juce::String dbtpText (float v)     { return v > -99.0f ? number (v) + " dBTP" : juce::String ("-"); }
juce::String luText (float v)       { return number (v) + " LU"; }

} // namespace Loudness
