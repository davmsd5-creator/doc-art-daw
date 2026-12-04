#pragma once
#include <JuceHeader.h>
#include <vector>

class MainComponent final : public juce::Component,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Track
    {
        juce::String name;
        juce::String type;
        juce::Colour colour;
    };

    void timerCallback() override;
    void addAudioTrack();
    void addInstrumentTrack();
    void toggleMixer();
    void togglePlaybackPreview();

    std::vector<Track> tracks;
    juce::TextButton addAudioButton { "+ Audio" };
    juce::TextButton addInstrumentButton { "+ Instrument" };
    juce::TextButton playButton { "PLAY" };
    juce::TextButton stopButton { "STOP" };
    juce::TextButton recordButton { "REC" };
    juce::TextButton mixerButton { "MIXER" };
    juce::TextButton zoomOutButton { "−" };
    juce::TextButton zoomInButton { "+" };

    bool mixerVisible = true;
    bool previewRunning = false;
    bool recordArmed = false;
    int previewStep = 0;
    float horizontalZoom = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
