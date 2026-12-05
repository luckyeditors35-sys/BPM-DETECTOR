#include <JuceHeader.h>
#include <atomic>
#include <vector>
#include <algorithm>
#include <cmath>

//==============================================================================
class BpmProcessor : public juce::AudioProcessor
{
public:
    BpmProcessor()
        : AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        envRate    = sr / hop;
        ring.assign ((size_t) std::round (envRate * windowSeconds), 0.0f);
        writePos = 0; filled = 0; hopCount = 0;
        lp = 0; energy = 0; hopSamples = 0; prevE = 0;
        history.clear();
        detectedBpm = 0.0f;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == l.getMainInputChannelSet()
            && ! l.getMainOutputChannelSet().isDisabled();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;

        // FL Studio ka project tempo (agar host de to)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    hostBpm = (float) *b;

        const int numCh = buffer.getNumChannels();
        const int n     = buffer.getNumSamples();
        if (numCh == 0 || ring.empty()) return;   // audio ko chhedte nahi, pass-through

        for (int i = 0; i < n; ++i)
        {
            float s = 0.0f;
            for (int c = 0; c < numCh; ++c) s += buffer.getReadPointer (c)[i];
            s /= (float) numCh;

            // low-pass: kick/bass par focus
            lp += 0.05f * (s - lp);
            energy += lp * lp;

            if (++hopSamples >= hop)
            {
                const float e = std::sqrt (energy / (float) hop);
                const float onset = std::max (0.0f, e - prevE);
                prevE = e;
                energy = 0; hopSamples = 0;

                ring[(size_t) writePos] = onset;
                writePos = (writePos + 1) % (int) ring.size();
                if (filled < (int) ring.size()) ++filled;

                // har ~0.5 second me analysis
                if (++hopCount >= (int) (envRate * 0.5))
                {
                    hopCount = 0;
                    if (filled >= (int) ring.size()) analyse();
                }
            }
        }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "BPM Detector"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    std::atomic<float> detectedBpm { 0.0f };
    std::atomic<float> hostBpm     { 0.0f };

private:
    void analyse()
    {
        const int n = (int) ring.size();
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i)
            x[(size_t) i] = ring[(size_t) ((writePos + i) % n)];

        float mean = 0;
        for (auto v : x) mean += v;
        mean /= (float) n;
        for (auto& v : x) v -= mean;

        float e0 = 0;
        for (auto v : x) e0 += v * v;
        if (e0 < 1.0e-9f) return;                 // silence

        const int minLag = std::max (2, (int) std::floor (envRate * 60.0 / 190.0));
        const int maxLag = std::min (n / 2, (int) std::ceil (envRate * 60.0 / 70.0));
        if (maxLag <= minLag + 2) return;

        std::vector<float> ac ((size_t) maxLag + 2, 0.0f);
        for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
        {
            float sum = 0;
            for (int i = 0; i + lag < n; ++i)
                sum += x[(size_t) i] * x[(size_t) (i + lag)];
            ac[(size_t) lag] = (sum / e0) * ((float) n / (float) (n - lag));
        }

        int best = minLag;
        for (int lag = minLag; lag <= maxLag; ++lag)
            if (ac[(size_t) lag] > ac[(size_t) best]) best = lag;

        // parabolic interpolation = zyada accurate BPM
        double lagF = best;
        const float a = ac[(size_t) best - 1], b = ac[(size_t) best], c = ac[(size_t) best + 1];
        const float denom = a - 2.0f * b + c;
        if (std::abs (denom) > 1.0e-9f)
            lagF += 0.5 * (a - c) / denom;

        double bpm = 60.0 * envRate / lagF;
        while (bpm < 80.0)  bpm *= 2.0;
        while (bpm > 170.0) bpm /= 2.0;

        // aakhri 7 results ka median = stable display
        history.push_back ((float) bpm);
        if (history.size() > 7) history.erase (history.begin());
        auto sorted = history;
        std::sort (sorted.begin(), sorted.end());
        detectedBpm = sorted[sorted.size() / 2];
    }

    static constexpr int    hop           = 512;
    static constexpr double windowSeconds = 8.0;

    double sampleRate = 44100.0, envRate = 44100.0 / 512.0;
    std::vector<float> ring, history;
    int   writePos = 0, filled = 0, hopCount = 0, hopSamples = 0;
    float lp = 0, energy = 0, prevE = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BpmProcessor)
};

//==============================================================================
class BpmEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BpmEditor (BpmProcessor& p) : AudioProcessorEditor (&p), proc (p)
    {
        setSize (320, 200);
        startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1b1b22));

        g.setColour (juce::Colours::grey);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText ("DETECTED BPM", 0, 15, getWidth(), 24, juce::Justification::centred);

        const float bpm = proc.detectedBpm.load();
        g.setColour (juce::Colour (0xffffa500));
        g.setFont (juce::FontOptions (64.0f, juce::Font::bold));
        g.drawText (bpm > 0 ? juce::String (bpm, 1) : juce::String ("--"),
                    0, 50, getWidth(), 80, juce::Justification::centred);

        g.setColour (juce::Colours::lightgrey);
        g.setFont (juce::FontOptions (14.0f));
        const float host = proc.hostBpm.load();
        g.drawText (bpm > 0 ? "Rounded: " + juce::String ((int) std::round (bpm))
                            : juce::String ("Song play karo, ~8 second wait karo"),
                    0, 135, getWidth(), 20, juce::Justification::centred);
        if (host > 0)
            g.drawText ("Project tempo: " + juce::String (host, 1),
                        0, 160, getWidth(), 20, juce::Justification::centred);
    }

private:
    void timerCallback() override { repaint(); }
    BpmProcessor& proc;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BpmEditor)
};

juce::AudioProcessorEditor* BpmProcessor::createEditor() { return new BpmEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BpmProcessor(); }
