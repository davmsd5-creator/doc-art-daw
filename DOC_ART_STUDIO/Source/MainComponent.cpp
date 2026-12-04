#include "MainComponent.h"

namespace
{
    const juce::Colour background       { 0xff171a20 };
    const juce::Colour panel            { 0xff20252d };
    const juce::Colour panelRaised      { 0xff292f39 };
    const juce::Colour line             { 0xff39414d };
    const juce::Colour textPrimary      { 0xffe6eaf0 };
    const juce::Colour textSecondary    { 0xff9aa5b4 };
    const juce::Colour accent           { 0xffd49a45 };
}

MainComponent::MainComponent()
{
    tracks = {
        { "01  Lead Vocal",       "AUDIO", juce::Colour(0xff438fbd) },
        { "02  Backing Vocals",   "AUDIO", juce::Colour(0xff8c70b5) },
        { "03  Guitar",           "AUDIO", juce::Colour(0xffbd8b4d) },
        { "04  Keys",             "AUDIO", juce::Colour(0xff4c9d88) },
        { "05  Bass",             "AUDIO", juce::Colour(0xffa66d58) },
        { "06  Drums",            "AUDIO", juce::Colour(0xffb45e68) },
        { "07  FX / Returns",     "BUS",   juce::Colour(0xff777f8c) }
    };

    auto styleButton = [](juce::TextButton& button, juce::Colour colour)
    {
        button.setColour(juce::TextButton::buttonColourId, colour);
        button.setColour(juce::TextButton::buttonOnColourId, colour.brighter(0.18f));
        button.setColour(juce::TextButton::textColourOffId, textPrimary);
        button.setColour(juce::TextButton::textColourOnId, textPrimary);
        button.setColour(juce::TextButton::outlineColourId, line);
        button.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    };

    for (auto* button : { &addAudioButton, &addInstrumentButton, &playButton,
                          &stopButton, &recordButton, &mixerButton,
                          &zoomOutButton, &zoomInButton })
    {
        addAndMakeVisible(*button);
        styleButton(*button, panelRaised);
    }

    styleButton(playButton, juce::Colour(0xff326e59));
    styleButton(recordButton, juce::Colour(0xff873f48));
    styleButton(addAudioButton, juce::Colour(0xff35495a));
    styleButton(addInstrumentButton, juce::Colour(0xff45405a));

    addAudioButton.onClick = [this] { addAudioTrack(); };
    addInstrumentButton.onClick = [this] { addInstrumentTrack(); };
    playButton.onClick = [this] { togglePlaybackPreview(); };
    stopButton.onClick = [this]
    {
        previewRunning = false;
        previewStep = 0;
        playButton.setButtonText("PLAY");
        repaint();
    };
    recordButton.onClick = [this]
    {
        recordArmed = !recordArmed;
        recordButton.setButtonText(recordArmed ? "ARMED" : "REC");
        repaint();
    };
    mixerButton.onClick = [this] { toggleMixer(); };
    zoomOutButton.onClick = [this]
    {
        horizontalZoom = juce::jmax(0.65f, horizontalZoom - 0.1f);
        repaint();
    };
    zoomInButton.onClick = [this]
    {
        horizontalZoom = juce::jmin(1.8f, horizontalZoom + 0.1f);
        repaint();
    };

    setSize(1440, 900);
    startTimerHz(8);
}

void MainComponent::resized()
{
    const int y = 42;
    addAudioButton.setBounds(14, y, 92, 30);
    addInstrumentButton.setBounds(112, y, 124, 30);
    playButton.setBounds(330, y, 64, 30);
    stopButton.setBounds(398, y, 64, 30);
    recordButton.setBounds(466, y, 64, 30);
    mixerButton.setBounds(getWidth() - 172, y, 76, 30);
    zoomOutButton.setBounds(getWidth() - 88, y, 32, 30);
    zoomInButton.setBounds(getWidth() - 52, y, 32, 30);
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(background);

    // Application menu and project header.
    g.setColour(panel);
    g.fillRect(0, 0, getWidth(), 34);
    g.setColour(textPrimary);
    g.setFont(juce::Font(15.0f, juce::Font::bold));
    g.drawText("DOC ART STUDIO", 16, 0, 190, 34, juce::Justification::centredLeft);
    g.setColour(textSecondary);
    g.setFont(12.0f);
    g.drawText("File    Edit    Project    Audio    MIDI    Studio    Workspace    Help",
               220, 0, 640, 34, juce::Justification::centredLeft);
    g.drawText("Untitled Project  •  48 kHz  •  24-bit", getWidth() - 340, 0, 324, 34,
               juce::Justification::centredRight);

    // Toolbar.
    g.setColour(juce::Colour(0xff1b2027));
    g.fillRect(0, 34, getWidth(), 48);
    g.setColour(line);
    g.drawHorizontalLine(81, 0.0f, (float) getWidth());

    // Transport information.
    g.setColour(textSecondary);
    g.setFont(11.0f);
    g.drawText("TEMPO", 555, 42, 48, 12, juce::Justification::centred);
    g.setColour(textPrimary);
    g.setFont(juce::Font(17.0f, juce::Font::bold));
    g.drawText("98.00", 555, 54, 48, 20, juce::Justification::centred);
    g.setColour(textSecondary);
    g.setFont(11.0f);
    g.drawText("SIGNATURE", 612, 42, 70, 12, juce::Justification::centred);
    g.setColour(textPrimary);
    g.setFont(juce::Font(17.0f, juce::Font::bold));
    g.drawText("4 / 4", 612, 54, 70, 20, juce::Justification::centred);
    g.setColour(textSecondary);
    g.setFont(11.0f);
    g.drawText("POSITION", 690, 42, 62, 12, juce::Justification::centred);
    g.setColour(textPrimary);
    g.setFont(juce::Font(17.0f, juce::Font::bold));
    g.drawText("001.01.01", 690, 54, 88, 20, juce::Justification::centred);

    const int leftWidth = 224;
    const int rulerTop = 90;
    const int rulerHeight = 32;
    const int trackTop = rulerTop + rulerHeight;
    const int mixerHeight = mixerVisible ? 238 : 0;
    const int trackAreaBottom = getHeight() - mixerHeight;
    const int trackHeight = 67;
    const int timelineX = leftWidth;
    const int timelineWidth = getWidth() - timelineX;

    // Left track header and timeline ruler.
    g.setColour(panel);
    g.fillRect(0, rulerTop, leftWidth, trackAreaBottom - rulerTop);
    g.fillRect(timelineX, rulerTop, timelineWidth, rulerHeight);
    g.setColour(line);
    g.drawVerticalLine(leftWidth, (float) rulerTop, (float) trackAreaBottom);
    g.drawHorizontalLine(trackTop, 0.0f, (float) getWidth());

    g.setColour(textSecondary);
    g.setFont(11.0f);
    g.drawText("TRACKS", 14, rulerTop, 120, rulerHeight, juce::Justification::centredLeft);
    g.drawText("ARRANGE", timelineX + 12, rulerTop, 120, rulerHeight,
               juce::Justification::centredLeft);

    // Bar ruler and grid.
    const float pixelsPerBar = 100.0f * horizontalZoom;
    const int firstBar = 1;
    for (int bar = firstBar; timelineX + (bar - firstBar) * pixelsPerBar < getWidth(); ++bar)
    {
        const float x = timelineX + (bar - firstBar) * pixelsPerBar;
        g.setColour(bar % 4 == 1 ? juce::Colour(0xff566170) : line);
        g.drawVerticalLine((int) x, (float) rulerTop, (float) trackAreaBottom);
        g.setColour(textSecondary);
        g.setFont(11.0f);
        g.drawText(juce::String(bar), (int) x + 5, rulerTop + 1, 35, 18,
                   juce::Justification::centredLeft);
    }

    // Track lanes and illustrative regions.
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const int y = trackTop + (int) i * trackHeight;
        if (y + trackHeight > trackAreaBottom)
            break;

        g.setColour(i % 2 == 0 ? juce::Colour(0xff1c222a) : juce::Colour(0xff20262f));
        g.fillRect(leftWidth + 1, y + 1, timelineWidth - 1, trackHeight - 1);
        g.setColour(line);
        g.drawHorizontalLine(y + trackHeight, 0.0f, (float) getWidth());

        g.setColour(tracks[i].colour);
        g.fillRect(0, y + 1, 4, trackHeight - 1);
        g.setColour(textPrimary);
        g.setFont(juce::Font(12.0f, juce::Font::bold));
        g.drawText(tracks[i].name, 14, y + 8, leftWidth - 24, 20,
                   juce::Justification::centredLeft);
        g.setColour(textSecondary);
        g.setFont(10.0f);
        g.drawText(tracks[i].type + "  •  Stereo", 14, y + 31, leftWidth - 24, 16,
                   juce::Justification::centredLeft);

        // Visual placeholders: regions are examples, not imported audio.
        const float clipX = leftWidth + (i == 0 ? 12.0f : 20.0f) + (i * 13.0f);
        const float clipW = juce::jmax(95.0f, 260.0f + (float)((i * 37) % 180));
        juce::Rectangle<float> clip(clipX, (float)y + 9.0f, clipW, 47.0f);
        g.setColour(tracks[i].colour.withAlpha(0.25f));
        g.fillRoundedRectangle(clip, 4.0f);
        g.setColour(tracks[i].colour.withAlpha(0.95f));
        g.drawRoundedRectangle(clip, 4.0f, 1.0f);
        g.setColour(textPrimary.withAlpha(0.8f));
        g.setFont(10.0f);
        g.drawText("Example region — no audio loaded",
                   clip.toNearestInt().reduced(8, 0), juce::Justification::centredLeft);
    }

    // Preview playhead, explicitly a UI preview marker only.
    if (previewRunning)
    {
        const float x = timelineX + 12.0f + (previewStep % 90) * 2.0f;
        g.setColour(accent);
        g.drawLine(x, (float) rulerTop, x, (float) trackAreaBottom, 2.0f);
    }

    // Lower-zone mixer.
    if (mixerVisible)
    {
        const int mixerY = getHeight() - mixerHeight;
        g.setColour(juce::Colour(0xff191e25));
        g.fillRect(0, mixerY, getWidth(), mixerHeight);
        g.setColour(line);
        g.drawHorizontalLine(mixerY, 0.0f, (float)getWidth());
        g.setColour(textPrimary);
        g.setFont(juce::Font(13.0f, juce::Font::bold));
        g.drawText("MIXCONSOLE", 14, mixerY + 8, 150, 22, juce::Justification::centredLeft);
        g.setColour(textSecondary);
        g.setFont(10.0f);
        g.drawText("Channel strips  •  Inserts  •  Sends  •  EQ  •  Routing",
                   150, mixerY + 8, 440, 22, juce::Justification::centredLeft);

        const int stripTop = mixerY + 38;
        const int stripWidth = 104;
        const int stripGap = 8;
        const int count = (getWidth() - 28) / (stripWidth + stripGap);
        for (int i = 0; i < count; ++i)
        {
            const int x = 14 + i * (stripWidth + stripGap);
            g.setColour(panel);
            g.fillRoundedRectangle((float)x, (float)stripTop, (float)stripWidth, 184.0f, 5.0f);
            g.setColour(line);
            g.drawRoundedRectangle((float)x, (float)stripTop, (float)stripWidth, 184.0f, 5.0f, 1.0f);
            g.setColour(textPrimary);
            g.setFont(11.0f);
            juce::String label = i < (int)tracks.size() ? tracks[(size_t)i].name : "MASTER";
            g.drawText(label, x + 5, stripTop + 7, stripWidth - 10, 18,
                       juce::Justification::centred);
            g.setColour(textSecondary);
            g.setFont(9.0f);
            g.drawText("INSERTS  +", x + 6, stripTop + 31, stripWidth - 12, 14);
            g.drawText("SENDS  +", x + 6, stripTop + 49, stripWidth - 12, 14);
            g.setColour(line);
            g.drawHorizontalLine(stripTop + 68, (float)x + 6, (float)x + stripWidth - 6);
            g.setColour(juce::Colour(0xff394650));
            g.fillRoundedRectangle((float)x + 43.0f, (float)stripTop + 83.0f, 18.0f, 75.0f, 4.0f);
            g.setColour(accent);
            g.fillRoundedRectangle((float)x + 49.0f, (float)stripTop + 119.0f, 6.0f, 17.0f, 2.0f);
            g.setColour(textSecondary);
            g.setFont(9.0f);
            g.drawText("-inf dB", x + 5, stripTop + 163, stripWidth - 10, 14,
                       juce::Justification::centred);
        }
    }

    // Bottom status strip.
    g.setColour(panel);
    g.fillRect(0, getHeight() - 22, getWidth(), 22);
    g.setColour(textSecondary);
    g.setFont(10.0f);
    g.drawText("DOC ART STUDIO 0.1.0  |  Interface foundation  |  Audio engine not connected yet",
               12, getHeight() - 21, getWidth() - 24, 20, juce::Justification::centredLeft);
}

void MainComponent::timerCallback()
{
    if (previewRunning)
    {
        ++previewStep;
        repaint();
    }
}

void MainComponent::addAudioTrack()
{
    const int n = (int)tracks.size() + 1;
    tracks.push_back({ juce::String(n).paddedLeft('0', 2) + "  Audio " + juce::String(n),
                       "AUDIO", juce::Colour(0xff438fbd) });
    repaint();
}

void MainComponent::addInstrumentTrack()
{
    const int n = (int)tracks.size() + 1;
    tracks.push_back({ juce::String(n).paddedLeft('0', 2) + "  Instrument " + juce::String(n),
                       "INSTRUMENT", juce::Colour(0xff8c70b5) });
    repaint();
}

void MainComponent::toggleMixer()
{
    mixerVisible = !mixerVisible;
    mixerButton.setButtonText(mixerVisible ? "MIXER" : "SHOW MIXER");
    repaint();
}

void MainComponent::togglePlaybackPreview()
{
    previewRunning = !previewRunning;
    playButton.setButtonText(previewRunning ? "PAUSE" : "PLAY");
    repaint();
}
