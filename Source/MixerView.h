#pragma once

#include "EditViewState.h"

//==============================================================================
/** Vumètre stéréo (vert / jaune / rouge) avec maintien des crêtes. */
class LevelMeter  : public juce::Component,
                    public juce::SettableTooltipClient,
                    private juce::Timer
{
public:
    LevelMeter();
    ~LevelMeter() override;

    void attachTo (te::LevelMeasurer*);
    void detach();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Pour le master : la source du vumètre peut changer (redémarrage du moteur). */
    std::function<te::LevelMeasurer*()> measurerProvider;

private:
    void timerCallback() override;
    static float dbToPos (float db)     { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); }

    juce::WeakReference<te::LevelMeasurer> measurer;
    te::LevelMeasurer::Client client;
    float levels[2] { -100.0f, -100.0f };
    float peaks[2]  { -100.0f, -100.0f };
    int peakHold[2] { 0, 0 };
    bool clipped = false;
};

//==============================================================================
/** Un emplacement d'effet (insert) dans une tranche de console. */
class PluginSlot  : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    PluginSlot (te::Plugin* pluginOrNull, int slotIndex);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    te::Plugin::Ptr plugin;
    const int index;

    std::function<void (int slotIndex)> onAddRequested;
    std::function<void (te::Plugin&)> onMenuRequested;
};

//==============================================================================
/** Une tranche de la console de mixage (piste audio ou master). */
class ChannelStrip  : public juce::Component,
                      private juce::Timer
{
public:
    /** Tranche d'une piste audio. */
    ChannelStrip (EditViewState&, te::AudioTrack&);

    /** Tranche master (sortie générale). */
    ChannelStrip (EditViewState&, te::Edit&);

    ~ChannelStrip() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void()> onShowPluginManager;

private:
    void initialise();
    void timerCallback() override;
    void updateFromModel();
    void rebuildSlots();
    te::PluginList* getPluginList() const;
    void showAddPluginMenu (int slotIndex);
    void showPluginMenu (te::Plugin&);
    void showAllInsertsMenu();

    EditViewState& viewState;
    te::Edit& edit;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track;   // nul pour le master
    te::Plugin::Ptr volumePlugin, meterPlugin;
    const bool isMaster;

    juce::OwnedArray<PluginSlot> slots;
    juce::TextButton overflowButton;
    juce::Array<te::Plugin*> lastInserts;
    juce::Array<bool> lastEnabled;

    juce::Slider fader, panKnob;
    juce::Label dbLabel, panLabel;
    LevelMeter meter;
    LetterButton muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo },
                 armButton { "R", Theme::record, juce::Colours::white };
};

//==============================================================================
/** La console de mixage : une tranche par piste + le master à droite. */
class MixerView  : public juce::Component,
                   private te::ValueTreeAllEventListener,
                   private juce::AsyncUpdater
{
public:
    MixerView (te::Edit&, EditViewState&);
    ~MixerView() override;

    void rebuild();
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onShowPluginManager;

private:
    void valueTreeChanged() override {}
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override     { rebuild(); }

    te::Edit& edit;
    EditViewState& viewState;
    juce::Viewport viewport;
    juce::Component stripsHolder;
    juce::OwnedArray<ChannelStrip> strips;
    std::unique_ptr<ChannelStrip> masterStrip;
    juce::Label titleLabel;
};
