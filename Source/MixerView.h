#pragma once

#include "EditViewState.h"
#include "Mixer.h"

//==============================================================================
/** Un vumètre vertical (1 ou 2 canaux), avec maintien de la crête. */
class MeterBar  : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    void setLevels (float leftDb, float rightDb, bool stereo);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override     { clipped = false; repaint(); }

    float getLeftDb() const     { return levelDb[0]; }

private:
    float levelDb[2] = { -100.0f, -100.0f }, peakDb[2] = { -100.0f, -100.0f };
    juce::uint32 peakTime[2] = { 0, 0 };
    bool isStereo = true, clipped = false;
};

//==============================================================================
/** Les 8 cases d'effets (inserts) d'une piste ou du Master. */
class InsertList  : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    InsertList (te::Edit&, std::function<te::PluginList*()> listGetter, std::function<void (const juce::String&)> message);

    /** Les chaînes d'effets (V6, étape 6) : enregistrer les effets de la piste, en recharger une. */
    void addChainItems (juce::PopupMenu&);
    void loadChain (const juce::String& name, bool replace);
    void loadChainNamed (const juce::String& name, bool replace, bool factory);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** Déplace l'effet de la case `from` vers la case `to` (glisser dans la liste), en une action à annuler. */
    bool moveEffect (int from, int to);

    /** Ouvre le menu des effets pour une case vide. */
    void chooseEffectForSlot (int slot);

    /** Ajoute l'effet choisi dans le menu (aussi utilisé par le test automatique) et ouvre sa fenêtre. */
    te::Plugin::Ptr addEffect (std::function<te::Plugin::Ptr (te::Edit&)> create, int slot);
    std::function<void()> onScanRequested;

private:
    int slotAt (int y) const;
    void showPluginMenu (te::Plugin&, int slot);

    int pressedSlot = -1, dropSlot = -1;     // l'effet cliqué ; la case visée quand on le glisse

    te::Edit& edit;
    std::function<te::PluginList*()> getList;
    std::function<void (const juce::String&)> showMessage;
};

//==============================================================================
/** Les envois d'une piste vers les pistes d'effet (Reverb, Delay...). */
class SendList  : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    explicit SendList (te::AudioTrack&, std::function<void (const juce::String&)> message = {});
    ~SendList() override    { endGesture(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    int getNumRows() const;
    static constexpr int rowHeight = 18;

    juce::Array<te::AudioTrack*> getFxTracks() const;
    juce::Rectangle<int> getBarArea (int row) const;
    int getNameWidth() const;

private:
    void setFromX (int row, int x);
    void refuseLoop (te::AudioTrack& fx);

    te::AudioTrack& track;
    std::function<void (const juce::String&)> showMessage;
    int draggingRow = -1;
    te::AutomatableParameter::Ptr gestureParam;    // le niveau tenu (le geste écrit l'automation en Touch, Latch, Écriture)

    void endGesture();
};

//==============================================================================
/** Ce qu'ont en commun les tranches de la console : nom, fader, panoramique, vumètre. */
class StripBase  : public juce::Component,
                   protected juce::Timer
{
public:
    StripBase (EditViewState&);

    static constexpr int faderMinHeight = 120;

    // Accès pour le test automatique
    juce::Slider& getFader()        { return fader; }
    juce::Slider& getPan()          { return pan; }
    MeterBar& getMeter()            { return meter; }

protected:
    void setupFader (te::VolumeAndPanPlugin*);
    void syncFader();
    void paintBackground (juce::Graphics&, juce::Colour colour, bool selected);

    EditViewState& viewState;
    te::Edit& edit;
    te::VolumeAndPanPlugin::Ptr volume;
    bool volumeGesture = false, panGesture = false;   // fader ou panoramique tenu (pour l'automation)

    juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    MeterBar meter;
    juce::TextButton valueButton;
    juce::Rectangle<int> faderArea;
};

//==============================================================================
/** La tranche d'une piste (audio, groupe ou effet). */
class ChannelStrip  : public StripBase,
                      private te::LevelMeasurer::Client
{
public:
    ChannelStrip (EditViewState&, te::AudioTrack&);
    ~ChannelStrip() override;

    te::AudioTrack& getTrack()      { return track; }
    InsertList& getInserts()        { return inserts; }
    SendList* getSends()            { return sends.get(); }
    juce::Button& getMuteButton()   { return muteButton; }
    juce::Button& getSoloButton()   { return soloButton; }
    juce::String getOutputText()    { return outputButton.getButtonText(); }
    juce::Button& getArmButton()    { return armButton; }
    juce::Button& getMonitorButton() { return monitorButton; }
    juce::Button& getInputButton()  { return inputButton; }
    juce::Button& getOutputButton() { return outputButton; }
    juce::String getInputText()     { return inputButton.getButtonText(); }

    /** Sans le nom en haut (dans l'inspecteur, qui l'affiche déjà). */
    void setShowsName (bool shouldShow)     { showsName = shouldShow; resized(); repaint(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    static constexpr int stripWidth = 112;

    /** La hauteur sous laquelle le fader et le vumètre n'ont plus leur place minimum. */
    int getMinimumHeight() const;

    std::function<void()> onScanRequested;
    std::function<void()> onShowRack;       // « Réglages de la voie » (dans la console)

    /** Le menu du clic droit sur la tranche (actions existantes seulement). */
    juce::PopupMenu createStripMenu();

private:
    void timerCallback() override;
    void showInputMenu();
    void showOutputMenu();
    bool holdsClips() const;
    void refreshState();     // les boutons et les noms (entrée, sortie) : tout de suite à la création, puis 5 fois par seconde

    juce::ReferenceCountedObjectPtr<te::AudioTrack> trackPtr;
    te::AudioTrack& track;
    te::Plugin::Ptr meterPlugin;
    te::LevelMeasurer* measurer = nullptr;

    InsertList inserts;
    std::unique_ptr<SendList> sends;
    juce::TextButton inputButton, outputButton;
    LetterButton muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo }, armButton { "R", Theme::record, juce::Colours::white };
    IconButton monitorButton { "ecoute", Icons::headphones(), Theme::monitor };
    int tick = 0;
    bool showsName = true;
    juce::Rectangle<int> nameArea;
};

//==============================================================================
/** La tranche d'une entrée de la carte son : son niveau en direct et les pistes qui enregistrent dessus. */
class InputStrip  : public StripBase
{
public:
    InputStrip (EditViewState&, te::InputDeviceInstance&);

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int stripWidth = 88;
    juce::String getInputName() const       { return inputName; }

private:
    void timerCallback() override;
    void showAssignMenu();

    /** L'entrée de la carte son (elle est recréée quand la carte son change : on la retrouve par son nom). */
    te::InputDeviceInstance* findInput() const;

    juce::String inputName;
    juce::TextButton assignButton;
    juce::String tracksText;
};

//==============================================================================
/** La tranche du Master : effets du Master, volume général, vumètre, sortie de la carte son. */
class MasterStrip  : public StripBase,
                     private te::LevelMeasurer::Client,
                     private te::TransportControl::Listener
{
public:
    explicit MasterStrip (EditViewState&);
    ~MasterStrip() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int stripWidth = 124;
    InsertList& getInserts()        { return inserts; }
    std::function<void()> onScanRequested;

    void mouseDown (const juce::MouseEvent&) override;
    juce::PopupMenu createMasterMenu();

private:
    void timerCallback() override;
    void playbackContextChanged() override      { attachMeter(); }
    void attachMeter();
    void detachMeter();

    InsertList inserts;
    juce::TextButton outputButton;
    te::EditPlaybackContext* registeredContext = nullptr;
};

//==============================================================================
/** Les réglages de la voie sélectionnée, en haut de la console (touche E), comme les réglages de voie de Cubase :
    inserts à gauche, EQ au centre, envois à droite. Rien d'inventé : ce sont les vrais inserts et envois de la piste ;
    au centre, l'EQ placé dans ses inserts (il n'y a pas d'EQ intégré à chaque tranche). */
class ConsoleRack  : public juce::Component,
                     private EditViewState::Listener,
                     private juce::Timer
{
public:
    explicit ConsoleRack (EditViewState&);
    ~ConsoleRack() override;

    static constexpr int rackHeight = 196;

    void paint (juce::Graphics&) override;
    void resized() override;

    te::AudioTrack* getTrack() const                { return track.get(); }
    InsertList* getInserts() const                  { return inserts.get(); }
    SendList* getSends() const                      { return sends.get(); }

    /** L'EQ de la piste : le premier EQ dans ses inserts (EQ DOC ART ou égaliseur 4 bandes), sinon nullptr. */
    te::Plugin* findEq() const;

    // Les boutons de l'EQ (clics et test automatique)
    juce::TextButton& getEqPowerButton()            { return eqPower; }
    juce::TextButton& getEqOpenButton()             { return eqOpen; }
    juce::TextButton& getEqAddButton()              { return eqAdd; }

private:
    void viewStateChanged() override;
    void timerCallback() override;
    void rebuild();
    void refresh();

    EditViewState& viewState;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track;
    std::unique_ptr<InsertList> inserts;
    std::unique_ptr<SendList> sends;
    juce::TextButton eqPower, eqOpen, eqAdd;
    juce::Rectangle<int> insertArea, eqArea, sendArea;
};

//==============================================================================
/** La console (F3), comme la MixConsole de Cubase : entrées, pistes, groupes, effets et Master. */
class MixerView  : public juce::Component,
                   private te::ValueTreeAllEventListener,
                   private juce::AsyncUpdater,
                   private juce::Timer
{
public:
    MixerView (EditViewState&);
    ~MixerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override       { rebuild(); }

    /** Crée les tranches (seulement quand la console est affichée : cachée, elle ne coûte rien). */
    void rebuild();

    /** Pour le test automatique. */
    ChannelStrip* findStrip (te::AudioTrack&);
    MasterStrip* getMasterStrip()                       { return master.get(); }
    int getNumInputStrips() const                       { return inputStrips.size(); }
    int getNumChannelStrips() const                     { return strips.size(); }

    /** Les réglages de la voie (en haut, touche E) : affichés ou non, gardé dans la session (« docartMixerRack »). */
    bool isRackShown() const                            { return rackWanted; }
    void setRackShown (bool);
    ConsoleRack& getRack()                              { return rack; }
    juce::TextButton& getRackButton()                   { return rackButton; }

    /** Ouvre la recherche des plugins VST3 / AU. */
    static void showPluginScanner (te::Engine&, juce::Component* parent);

private:
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override       { rebuild(); }
    void timerCallback() override           { if (isShowing()) rebuild(); }   // la carte son a pu changer d'entrées

    EditViewState& viewState;
    te::Edit& edit;

    juce::Viewport viewport;
    juce::Component holder;
    juce::OwnedArray<InputStrip> inputStrips;
    juce::OwnedArray<ChannelStrip> strips;
    std::unique_ptr<MasterStrip> master;
    juce::TextButton scanButton, closeButton, rackButton;
    ConsoleRack rack { viewState };
    bool rackWanted = true;     // le choix (E) ; sur un écran trop petit, la zone se masque seule pour garder les faders
    juce::String lastLayout;
};
