# Audit de la V5 (avant la V6)

Base : Tracktion Engine + JUCE 8, C++20, 34 000 lignes dans `Source/`, 425 tests automatiques
(`--selftest`) qui passent sur Mac Intel, Mac Apple Silicon et Windows à chaque envoi.

## Ce qui marche déjà (on ne le refait pas)

| Domaine | Fonctions vérifiées | Fichiers |
|---|---|---|
| Session voix | modèle (Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix), tempo, tonalité, import du beat (tempo et tonalité trouvés à l'écoute) | VocalSession, BeatAnalysis |
| Enregistrement | plusieurs pistes armées en même temps (une entrée par piste), écoute au casque, décompte, métronome, boucle | EditHelpers, TransportBar, Lanes |
| Prises | couloirs de prises dans la même piste, choix des passages, écoute d'une prise seule, masquer, supprimer, envoyer vers une nouvelle piste | Lanes, ArrangeView |
| Pistes | sans limite : audio mono/stéréo, groupe, effet, dossier ; entrées, sorties, envois | Tracks, AddTrackDialog |
| Édition | scinder, déplacer, copier, bords, fondus, volume de clip, normaliser, presse-papiers, cadre, grille, sections | ClipEdit, Sections, ArrangeView |
| Console | tranches (entrées, pistes, groupes, effets, Master), 8 inserts, envois pré/post, VST3 et AU (recherche à part) | MixerView, Mixer |
| Effets maison | DOC ART Voix, Justesse, Nettoyage, Master ; réglages d'usine et « mes réglages » | VoiceChain, PitchCorrect, Denoise, Master, Presets |
| Voix | Accorder (notes, harmonies, MIDI), aligner, respirations | Tuning, Align, Clean |
| Mix / master | mix des voix proposé, master à -14 LUFS / -1 dBTP, mesure BS.1770 | AutoMix, AutoMaster, Loudness |
| Export | mix et pistes séparées, morceau / boucle / section, WAV 16/24/32 flottant, 44,1/48 kHz | Export |

## Ce qui manque ou reste limité

1. **Automatisation : absente** (ni volume, ni panoramique, ni paramètres d'effets, pas de couloirs d'automation).
2. **Effets** : pas d'architecture commune (chaque effet recode ses paramètres et sa fenêtre ; le bouton rotatif est copié dans 3 fichiers) ;
   pas d'égaliseur paramétrique avec analyseur, de compresseur complet, de reverb à espaces, de delay synchronisé,
   de stéréo, de gate, de transient shaper ; les effets génériques du moteur (Reverb, Delay, EQ 4 bandes, Compresseur) n'ont pas de vraie fenêtre.
3. **Prises** : pas de fondu automatique aux raccords entre passages de prises différentes.
4. **Édition** : pas de marqueurs (seulement les sections), raccourcis non personnalisables.
5. **Plugins externes** : pas de catégories, pas de chaînes d'effets à enregistrer, rien quand un plugin manque à l'ouverture, pas de réglages enregistrés pour les plugins externes.
6. **Projet** : pas de sauvegarde automatique ni de récupération après incident, pas d'historique visible, pas de recherche des fichiers audio manquants.
7. **Export** : WAV seulement, 44,1/48 kHz seulement, pas d'export des groupes et bus, pas de dither en 16 bits.
8. **Moteur** : pas de mesure de charge processeur ni de décrochages, pas de test de charge (beaucoup de pistes et d'effets).

## Ordre de la V6

1. Architecture commune des effets + DOC ART EQ (paramétrique, analyseur)
2. Dynamique : Compresseur, Gate/Expander, De-Esser, Transient Shaper, Limiteur/Maximiseur
3. Espace et couleur : Reverb (espaces), Delay (tempo), Saturation/Exciter, Stereo Imager (phase)
4. Automatisation (volume, panoramique, paramètres ; courbes sur la timeline ; Read, Write, Touch, Latch)
5. Prises et édition : fondus aux raccords, restaurer une prise, marqueurs, raccourcis personnalisables
6. Plugins externes : catégories, chaînes d'effets, plugins manquants, réglages
7. Projet : sauvegarde automatique, récupération, historique, fichiers manquants
8. Export pro : groupes et bus, formats, fréquences, dither
9. Moteur : charge processeur, décrochages, test de charge
10. Les effets DOC ART en VST3 / AU (cible séparée, testée à part)
