#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "FrenchText.h"

//==============================================================================
/** L'architecture commune des effets DOC ART (V6).

    Un effet, c'est :
      - un Descriptor : son nom, ses paramètres (ParamSpec), ses réglages d'usine, la disposition de sa fenêtre ;
      - un Processor : le traitement du son, sans rien savoir du studio (il pourra aussi tourner dans un VST3 / AU) ;
      - un hôte (EditorHost) : le studio, qui donne les paramètres automatisables, l'enregistrement dans
        le projet, le contournement, les réglages, et ajoute à chaque effet un gain d'Entrée et de Sortie.
    La fenêtre (FxUi) est la même pour tous : en-tête, réglages, contournement, Entrée / Sortie avec vumètres,
    puis l'affichage et les boutons propres à l'effet. */
namespace Fx
{
    enum class Unit { plain, db, hz, ms, seconds, percent, ratio, choice };

    struct ParamSpec
    {
        juce::String id;            // identifiant stable (enregistré dans les projets) : ne jamais le changer
        juce::String name;          // nom complet (automatisation, menus)
        juce::String label;         // étiquette courte (au-dessus du bouton)
        float min = 0.0f, max = 1.0f, def = 0.0f;
        Unit unit = Unit::plain;
        float centre = 0.0f;        // valeur au milieu de la course (0 : linéaire)
        juce::StringArray choices;  // pour Unit::choice (valeurs 0, 1, 2...)
        int decimals = 1;
        bool instant = false;       // change tout de suite, sans glisser (ex. lookahead : un retard qui glisse ferait un « wouh »)

        juce::NormalisableRange<float> getRange() const;
        juce::String toText (float value) const;
        float fromText (const juce::String&) const;
        bool isChoice() const       { return unit == Unit::choice; }
        bool isBipolar() const      { return min < 0.0f && max > 0.0f; }
    };

    /** Raccourcis pour écrire les descripteurs. */
    ParamSpec db (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, int decimals = 1);
    ParamSpec hz (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre = 0.0f);
    ParamSpec ms (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre = 0.0f, int decimals = 1);
    ParamSpec percent (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def);
    ParamSpec ratio (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre = 0.0f);
    ParamSpec plain (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, int decimals = 1, float centre = 0.0f);
    ParamSpec seconds (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre = 0.0f);
    ParamSpec choice (const juce::String& id, const juce::String& name, const juce::String& label, juce::StringArray choices, int def);
    ParamSpec toggle (const juce::String& id, const juce::String& name, const juce::String& label, bool def);

    /** Les deux paramètres que l'hôte ajoute à chaque effet. */
    const ParamSpec& inputSpec();
    const ParamSpec& outputSpec();

    struct Preset
    {
        juce::String name;
        std::vector<std::pair<juce::String, float>> values;     // les paramètres absents prennent leur valeur par défaut
        juce::String category;                                  // facultatif : rangement du menu (Vocals, Drums...)
    };

    struct Section
    {
        juce::String title;
        juce::StringArray ids;
    };

    //==============================================================================
    /** Les compteurs partagés entre le son et la fenêtre (sans verrou). */
    struct Meters
    {
        std::atomic<float> in[2] {}, out[2] {};         // crêtes (linéaire), relevées par la fenêtre
        std::atomic<float> reduction { 0.0f };          // réduction de gain (dB, positive), la plus forte depuis le relevé
        std::atomic<float> values[8] {};                // libres, propres à chaque effet

        static void raise (std::atomic<float>& a, float v) noexcept
        {
            if (v > a.load (std::memory_order_relaxed))
                a.store (v, std::memory_order_relaxed);
        }

        static float take (std::atomic<float>& a) noexcept     { return a.exchange (0.0f); }
    };

    /** Une file sans verrou : le son pousse des échantillons (mono), la fenêtre les lit (analyseurs). */
    class SampleFifo
    {
    public:
        explicit SampleFifo (int capacity = 16384) : fifo (capacity), buffer ((size_t) capacity, 0.0f) {}

        void push (const float* const* channels, int numChannels, int numSamples) noexcept;
        void pushStereo (const float* const* channels, int numChannels, int numSamples) noexcept;  // L et R entrelacés
        void pushValues (const float* values, int count) noexcept;   // tel quel (des mesures, pas du son)
        int pull (float* dest, int maxSamples) noexcept;
        int getNumReady() const noexcept    { return fifo.getNumReady(); }

    private:
        juce::AbstractFifo fifo;
        std::vector<float> buffer;
    };

    struct ProcessContext
    {
        double sampleRate = 44100.0;
        double bpm = 120.0;
        bool playing = false;
        const float* const* sidechain = nullptr;   // sidechain externe (une autre piste), s'il est branché
        int numSidechainChannels = 0;
    };

    //==============================================================================
    /** Lissage d'un paramètre (étape 9) : quand un réglage change d'un coup (bouton tourné,
        automation, preset), la valeur glisse vers sa cible en ~20 ms au lieu de sauter :
        pas de clic ni de « zipper » dans le son. Les paramètres à choix ne passent pas ici. */
    struct ParamSmoother
    {
        void reset (float value) noexcept               { current = value; started = true; }
        float get() const noexcept                      { return current; }

        /** Avance d'un bloc de `numSamples` vers `target` et renvoie la valeur du bloc. */
        float next (float target, int numSamples, double sampleRate) noexcept
        {
            if (! started)
            {
                reset (target);
                return current;
            }

            const double blockSeconds = sampleRate > 0.0 ? (double) numSamples / sampleRate : 0.0;
            const float k = (float) (1.0 - std::exp (-blockSeconds / 0.020));   // constante de temps : 20 ms
            current += (target - current) * k;

            if (std::abs (target - current) < 1.0e-6f)
                current = target;

            return current;
        }

        float current = 0.0f;
        bool started = false;
    };

    //==============================================================================
    /** Le traitement du son d'un effet. Tout se passe sur le fil audio : pas d'allocation dans process(). */
    class Processor
    {
    public:
        virtual ~Processor() = default;

        virtual void prepare (double sampleRate, int maxBlockSize) = 0;
        virtual void reset() = 0;

        /** `params` : les valeurs des paramètres de l'effet, dans l'ordre du descripteur (sans Entrée / Sortie). */
        virtual void process (float* const* channels, int numChannels, int numSamples,
                              const float* params, const ProcessContext&) noexcept = 0;

        virtual int getLatencySamples() const       { return 0; }
        /** La latence pour ces réglages (effets dont la latence suit un réglage, ex. lookahead). */
        virtual int getLatencyFor (const float* /*params*/) const       { return getLatencySamples(); }
        virtual double getTailSeconds (const float* /*params*/) const   { return 0.0; }

        Meters* meters = nullptr;           // donnés par l'hôte
        SampleFifo* analyzer = nullptr;
    };

    class EditorHost;

    //==============================================================================
    struct Descriptor
    {
        juce::String xmlType, name, shortName, tagline, category;
        juce::String menuHint;              // dans le menu des effets : « DOC ART EQ (égaliseur paramétrique) »
        std::vector<ParamSpec> params;
        std::vector<Section> sections;
        std::vector<Preset> presets;
        std::function<std::unique_ptr<Processor>()> createProcessor;

        /** Facultatif : l'affichage propre à l'effet (au-dessus des boutons, ou toute la place si pas de sections). */
        std::function<std::unique_ptr<juce::Component> (EditorHost&)> createDisplay;
        int displayHeight = 0;
        int width = 780, height = 430;
        bool wantsTempo = false;
        int analyzerCapacity = 0;           // > 0 : l'hôte crée une file pour l'analyseur
        bool sidechain = false;             // accepte un sidechain externe (entrées 3 et 4)
        bool resizable = false;             // fenêtre agrandissable à la souris (taille gardée dans le projet)
        int minWidth = 0, minHeight = 0;    // taille mini si agrandissable (0 = width x height)
        bool scalable = false;              // fenêtre à l'échelle : même dessin de 50 à 200 %, échelle gardée dans le projet
        bool latencyCanChange = false;      // la latence suit un réglage : l'hôte relance le rendu quand elle change

        /** Facultatif : une fenêtre entièrement propre à l'effet (sinon la fenêtre commune). */
        std::function<std::unique_ptr<juce::Component> (EditorHost&)> createEditor;

        int indexOf (const juce::String& id) const;
    };

    //==============================================================================
    /** Un paramètre, vu par la fenêtre. */
    class ParamHandle
    {
    public:
        virtual ~ParamHandle() = default;
        virtual float get() const = 0;
        virtual void set (float value) = 0;
        virtual void beginGesture() = 0;
        virtual void endGesture() = 0;

        const ParamSpec& getSpec() const    { return *spec; }
        juce::String getText() const        { return spec->toText (get()); }

    protected:
        const ParamSpec* spec = nullptr;
    };

    /** Ce que la fenêtre voit d'un effet (le studio, ou un VST3 / AU). */
    class EditorHost
    {
    public:
        virtual ~EditorHost() = default;
        virtual const Descriptor& getDescriptor() const = 0;
        virtual ParamHandle* getParam (const juce::String& id) = 0;    // aussi "in" et "out"
        virtual Meters& getMeters() = 0;
        virtual SampleFifo* getAnalyzer() = 0;
        virtual bool isBypassed() const = 0;
        virtual void setBypassed (bool) = 0;
        virtual std::unique_ptr<juce::Component> createPresetBar() = 0;
        virtual double getSampleRate() const = 0;
        virtual double getBpm() const = 0;
    };

    //==============================================================================
    inline float dbToGain (float db) noexcept    { return db <= -120.0f ? 0.0f : std::exp (db * 0.11512925464970229f); }
    inline float gainToDb (float g) noexcept     { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }
    juce::String commaNumber (float v, int decimals);
}
