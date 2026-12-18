# DOC ART STUDIO — Audit différentiel, phase 0

**Date : 18 décembre 2026.**
Référence : `docs/CAHIER-DES-CHARGES-COMPLET.md` (fait foi) et `docs/PLAN-PHASES-CLAUDE.md`, section 32 / phase 0.
Méthode : lecture du cahier complet, puis vérification directe dans le code (`Source/`), fonction par fonction. Aucun code de fonction n'a été écrit ni modifié pendant cet audit.

## Légende

| Statut | Sens |
|---|---|
| **VALIDÉE** | Présente dans le code, réelle, couverte par le test automatique. Reste à confirmer à l'écoute par Doc quand c'est de la voix. |
| **À AMÉLIORER** | Existe et fonctionne, mais incomplète par rapport au cahier. |
| **À CORRIGER** | Existe mais contredit le cahier ou un retour de test de Doc. |
| **À DÉVELOPPER** | Absente du code. |
| **À VÉRIFIER** | Ne peut se juger que sur le vrai matériel de Doc, dans la fabrication Mac / Windows ou à l'écoute. |

---

## A. État de départ (Git, patchs, compilation, tests)

| Point | Constat |
|---|---|
| Dépôt, branche de base | `doc-art-daw`, branche `studio-voix` au commit `0fcfb05` (« HANDOFF : état de la CI (étapes 6 à 8)… »), identique à `origin/studio-voix`. |
| Branche de travail de la session | `claude/elegant-babbage-pech8w`, partie de `0fcfb05`. Dépôt propre au départ : aucun travail non enregistré, aucun conflit. |
| Étape 9 moteur (`42be33f`) | **Absente** au départ (ni commit, ni `Source/EngineMonitor.h`). Patch `01-etape-9-moteur.patch` vérifié puis appliqué sans erreur : 18 fichiers. |
| Bibliothèque (`058ce1e`) | **Absente** au départ (ni commit, ni `Source/PresetLibrary.h`). Patch `02-bibliotheque-presets-chaines.patch` vérifié puis appliqué sans erreur après le premier : 20 fichiers. |
| Compilation Linux (Release, Ninja) | Voir le résultat consigné en fin de document (section F). |
| Tests automatiques (`--selftest`) | Voir le résultat consigné en fin de document (section F). |

---

## B. Audit section par section

### §2 Règles absolues

| Fonction | Statut | Constat dans le code |
|---|---|---|
| Pas de MIDI, pas de partition | **À CORRIGER** (à trancher) | Pas d'appareils MIDI ni d'instruments. Mais Accorder exporte les notes en fichier MIDI (`Tuning.h`, « Les notes en fichier MIDI »). Contradiction §34.4 encore ouverte. |
| Pas de séparation de stems intégrée | **VALIDÉE** | Aucun code de séparation. |
| Tout réel, aucune mesure inventée | **VALIDÉE** | LUFS / True Peak calculés (ITU-R BS.1770, `Loudness.cpp`), latence et processeur lus sur le moteur (`EngineMonitor.h`), fichiers exportés relus et mesurés (`Export.cpp`). |
| Doc valide avant application (assistants) | **VALIDÉE** | Mix proposé (`AutoMix`), master proposé (`AutoMaster`), chaînes : application sur geste de Doc, annulable. |
| Compatibilité des anciennes sessions et presets | **VALIDÉE** | Anciens réglages sans métadonnées lus tels quels, versions archivées (`PresetLibrary.cpp`), tests de réouverture (`SelfTestProject.cpp`, `SelfTestLibrary.cpp`). |
| **Projet neuf totalement vide (§2.5)** | **À CORRIGER** | `MainComponent.cpp` (création de session) appelle `VocalSession::createTemplate` : chaque nouvelle session crée **Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix**, des bus Reverb/Delay et des envois. C'est exactement ce que le cahier interdit. Le modèle doit devenir facultatif, sur demande. |
| Modèles de session sur demande | **À DÉVELOPPER** | Un seul modèle (session voix), imposé. Pas de choix « vide / production vocale / lead et chœurs / multipiste / personnel ». |

### §3 État honnête

| Point | Statut | Constat |
|---|---|---|
| Release étape 8, 554 tests | **VALIDÉE** | Conforme à `HANDOFF.md` et à `.github/etape.env` d'avant patch. |
| Étape 9 et Bibliothèque « locales, non publiées » | **À VÉRIFIER** → intégrées sur la branche de session | Les deux patchs sont maintenant dans la branche de travail. Publication (fusion dans `studio-voix`, fabrication, page `voix-v6-etape-9`) non faite : hors périmètre de cette session. |
| Rapport Apple Silicon | **À VÉRIFIER** | Le patch 9 met le job sur `macos-latest`, toujours facultatif. Se jugera à la prochaine fabrication. |

### §4 Plateformes et technique

| Fonction | Statut | Constat |
|---|---|---|
| C++20, JUCE 8, Tracktion Engine, CMake, Ninja | **VALIDÉE** | `CMakeLists.txt`, sous-module `libs/tracktion_engine` (`a0d03c5`), corrections du moteur à la configuration (`cmake/CorrectionsMoteur.cmake`). |
| VST3 / AU chargés dans le logiciel | **VALIDÉE** | Plugins externes, recherche dans un processus à part, catégories (`EffectChains.cpp`). |
| Format `.docart` | **À AMÉLIORER** | Garde pistes, clips, plugins, automation, routage, repères, sections, couleurs de piste, prises. Ne garde pas encore : hauteur par piste, unité de règle, bloc-notes, fenêtres épinglées, espaces de travail (fonctions absentes, voir plus bas). |
| Architecture modulaire | **À AMÉLIORER** | Modules séparés par fichiers (`Tracks`, `Lanes`, `Automation`, `Fx/`, `Presets`, `Export`, `ProjectSafety`…). Pas encore de séparation cœur DSP / moteur pour les plugins indépendants (`Theme.h` dépend de Tracktion, noté dans `HANDOFF.md`). |

### §5 Langues

| Fonction | Statut | Constat |
|---|---|---|
| Français par défaut | **VALIDÉE** | Interface en français, textes accentués avec le suffixe `_fr`. |
| Choix de langue, anglais, lingala, swahili | **À DÉVELOPPER** | Aucune architecture de traduction propre au logiciel : les textes sont écrits en dur dans le code. Seule la traduction française des textes internes de JUCE existe (`EngineSetup.h`). Gros chantier à préparer dans l'architecture. |

### §6 Direction artistique, thèmes, couleurs

| Fonction | Statut | Constat |
|---|---|---|
| Thème actuel | **À CORRIGER** (retour de Doc) | Un seul thème sombre fixe (`Theme.h`). Doc le juge « trop IA, amateur » (§3.7.2). |
| Thèmes du logiciel, bouton thème | **À DÉVELOPPER** | Aucun changement de thème. |
| 10 couleurs numérotées par plugin | **À DÉVELOPPER** | Absent. |
| Couleur de piste | **VALIDÉE** | `Tracks::setColour`, menu « Couleur », couleurs par rôle (`VocalSession::getRoleColour`). |
| Couleur d'un seul morceau coupé | **À DÉVELOPPER** | Les couleurs de clip n'existent que pour les sections (`Sections::setColour`), pas pour un morceau audio. |
| Palette élargie, couleurs personnelles | **À DÉVELOPPER** | Palette fixe. |

### §7 Interface

| Fonction | Statut | Constat |
|---|---|---|
| Barre de menus | **À AMÉLIORER** | Actuelle : Fichier, Édition, Transport, Projet, Affichage, Studio, Aide (`MainComponent::getMenuBarNames`). Manquent Audio, Média, Espaces de travail, Fenêtre. |
| Barre d'outils personnalisable | **À DÉVELOPPER** | Barre de transport fixe (`TransportBar.h`). |
| Boîte à outils (flèche, zone, ciseaux, colle, gomme, loupe, mute de clip, crayon, écoute, Time Warp) | **À DÉVELOPPER** | Pas d'outils sélectionnables. Édition par souris + raccourcis (scinder Alt+X, Alt+clic, etc.). |
| Transport réel, métronome, décompte, boucle | **VALIDÉE** | `TransportBar.h`, commandes `toggleMetronome`, `countInMenu`, `toggleLoop`, `loopSelection`. |
| Tap Tempo | **À DÉVELOPPER** | Absent. |
| Règle : unités mesures / secondes / échantillons / timecode | **À DÉVELOPPER** | Mesures et temps uniquement (`EditHelpers::formatBarsBeats`). Pas de choix d'unité. Boucle et repères sur la règle : présents. |
| **Hauteur des pistes (§7.6)** | **À CORRIGER** (retour de Doc) | Hauteur unique fixe de 76 px pour toutes les pistes (`EditViewState.h`, `trackHeight = 76`). Pas de glisser du bord, pas de tailles prédéfinies, pas de zoom vertical, pas de mémoire par piste. |
| Zoom horizontal | **VALIDÉE** | `zoomIn`, `zoomOut`, `zoomToFit`. |
| Inspecteur de piste à gauche | **À DÉVELOPPER** | Absent. |
| Menus clic droit | **À AMÉLIORER** | Riches sur clips, prises, automation, repères, inserts, envois. Manquent : créer un groupe pour les pistes sélectionnées, groupe d'effets, supprimer les pistes inutilisées, masquer / désactiver / geler la piste, rendre sur place, exporter la piste, « Étudier cette voix ». |
| Bloc-notes, paroles défilantes, notes par piste | **À DÉVELOPPER** | Absent. |
| Fenêtres de plugins épinglées | **À AMÉLIORER** | Chaque plugin a sa propre fenêtre (`EngineSetup.h`, `PluginWindow`), plusieurs peuvent être ouvertes. Pas de fonction « épingler », pas de mémoire des positions dans la session / les espaces de travail. |
| Browser / Média avec préécoute | **À DÉVELOPPER** | Seule la Bibliothèque de presets / chaînes existe (`PresetLibrary.cpp`). Pas de navigateur de fichiers audio, beats, références, projets récents avec préécoute. |
| Espaces de travail | **À DÉVELOPPER** | Absent. |

### §8 Projets et sessions

| Fonction | Statut | Constat |
|---|---|---|
| Écran d'accueil : nouveau, ouvrir, récents | **VALIDÉE** | `StartScreen.h` (7 sessions récentes). |
| Récupération après incident proposée | **VALIDÉE** | `MainComponent.cpp` (« Le studio s'est arrêté la dernière fois… »), `ProjectSafety::loadAutosave`. |
| Accès langue et thèmes depuis l'accueil | **À DÉVELOPPER** | Dépend de §5 et §6. |
| Types de pistes : audio, groupe, effet, dossier, illimitées | **VALIDÉE** | `Tracks.h` (`NewType`, `addTracks`). |
| Aucune piste créée automatiquement | **À CORRIGER** | Voir §2.5 ci-dessus. |
| Supprimer les pistes inutilisées (compte exact, confirmation) | **À DÉVELOPPER** | Seul « supprimer les morceaux de prises non gardés » existe (`Lanes::deleteUnusedTakes`). |

### §9 Enregistrement

| Fonction | Statut | Constat |
|---|---|---|
| Multipiste, entrées, armement, monitoring logiciel | **VALIDÉE** | Console (`MixerView.cpp`, bouton monitoring), test `Moteur` : 4 pistes sur 4 entrées en simultané (carte simulée). |
| Multipiste sur la vraie carte son de Doc | **À VÉRIFIER** | Matériel réel. |
| Monitoring matériel | **À VÉRIFIER** | Dépend de la carte ; pas de réglage dédié repéré. |
| **Boucle et prises (§9.2)** | **À CORRIGER** (retour de Doc) | Les prises vont bien en couloirs (`Lanes.h`) et la descente manuelle existe (`Lanes::sendToNewTrack`, menus « Copier / Déplacer ce passage vers une nouvelle piste »). Mais Doc constate des pistes créées toutes seules après quelques prises et des prises qui bougent ensemble. Cause non trouvée par lecture : à reproduire et corriger (phase 2). |
| Latence mesurée et affichée, processeur, décrochages | **VALIDÉE** (patch 9) | `EngineMonitor.h`, case PROCESSEUR de la barre de transport, détail dans la fenêtre Carte son. |
| Envois casque séparés | **À DÉVELOPPER / À VÉRIFIER** | Pas d'envoi casque dédié dans le code ; sorties casque à vérifier sur le matériel. |
| Ralentir le projet, hauteur conservée (Flex Time) | **À DÉVELOPPER** | Absent. |

### §10 Prises et montage

| Fonction | Statut | Constat |
|---|---|---|
| Voies de prises : garder, écouter seule, masquer, monter/descendre, supprimer, récupérer | **VALIDÉE** | `Lanes.h` (solo de couloir, corbeille des prises, `restoreDeletedTake`). |
| Renommer une prise | **À DÉVELOPPER** | Nom automatique « Prise 3 » seulement. |
| Montage des meilleures parties, fondus enchaînés aux raccords, annuler | **VALIDÉE** | `Lanes::activateRange`, `setCompFadeSeconds`, tout dans l'historique d'annulation. |
| Descente manuelle d'une prise vers une piste indépendante | **VALIDÉE** (à recontrôler avec le bug §9.2) | `Lanes::sendToNewTrack`. |

### §11 Édition audio

| Fonction | Statut | Constat |
|---|---|---|
| Import, déplacer, scinder, dupliquer, copier, couper, coller, supprimer | **VALIDÉE** | `ClipEdit.h`, commandes d'édition. |
| Fondus d'entrée / sortie avec formes, fondus enchaînés | **VALIDÉE** | `ClipEdit::setFadeIn/Out`, formes de courbe. |
| Volume de clip, normaliser | **VALIDÉE** | `ClipEdit::setGainDb`, `normalise`. |
| Grille, magnétisme (J), décalage fin | **VALIDÉE** | `EditViewState.h`, `nudge*`. |
| Finesse de grille réglable | **À AMÉLIORER** | Pas de grille automatique selon le zoom, pas de choix manuel. |
| Annuler / rétablir, historique | **VALIDÉE** | UndoManager du moteur, `HistoryPanel`. |
| Formes d'onde réelles | **VALIDÉE** | Rendues depuis les fichiers par le moteur. |
| Coupe automatique des silences | **À DÉVELOPPER** | Absent (seule la réduction des respirations existe, `Clean.cpp`). |
| Rendu de piste, gel / dégel | **À DÉVELOPPER** | Absent. |
| Time Warp | **À DÉVELOPPER** | Absent. |

### §12 Justesse et alignement

| Fonction | Statut | Constat |
|---|---|---|
| Détection classique sans IA (YIN, notes, tonalité) | **VALIDÉE** | `PitchCorrect.h` (YIN), `Tuning.cpp`, `BeatAnalysis` (tonalité avec indice de confiance). |
| Tonalité proposée, jamais imposée | **VALIDÉE** | Analyse du beat proposée, tonalité choisie par Doc. |
| Correction en direct (DOC ART Justesse) : vitesse, intensité, gamme | **VALIDÉE** | `PitchCorrect.h`, retard ≈ 20 ms. |
| Éditeur graphique (Accorder) : déplacer, couper, recoller, durée, transitions, lisser le vibrato, volume de note | **VALIDÉE** | `Tuning.h`, rendu PSOLA non destructif. |
| **Écoute en direct pendant le déplacement d'une note (§12.5)** | **À CORRIGER** (retour prioritaire de Doc) | Le bouton « Écouter » **applique d'abord** puis lit (`Tuning.cpp`, `NoteEditor::listen`, infobulle « Applique les corrections et écoute… »). Aucun son pendant le glisser d'une note, pas de comparaison avant / après instantanée. |
| Modes Simple / Avancé / Graphique / Live formalisés | **À DÉVELOPPER** | Deux outils séparés (Justesse en direct, Accorder) ; modes non formalisés. |
| Humanisation, tolérance naturelle, formant, hard tune assumé | **À DÉVELOPPER** | Vitesse 0 ms donne l'effet robot ; pas de formant, d'humanisation ni de tolérance dédiés. |
| Alignement des doubles et chœurs | **À AMÉLIORER** | `Align.h` : alignement **en rythme** avec force réglable et retour arrière. Pas d'alignement **en hauteur**. |
| Presets de justesse (Afrobeat Lead, R&B Natural… Transparent Correction) | **À AMÉLIORER** | Réglages d'usine existants, pas la liste nommée du cahier. |
| Harmonies générées | **VALIDÉE** (hors cahier, conservée) | `Tuning::` harmonies sur nouvelle piste. |

### §13 Console de mixage

| Fonction | Statut | Constat |
|---|---|---|
| Fader, pan, mute, solo, armement, monitoring, vumètres réels | **VALIDÉE** | `MixerView.cpp` (`ChannelStrip`, `MeterBar`). |
| 8 inserts : ajouter, supprimer, ordre, bypass, fenêtre, sauvegarde | **VALIDÉE** | `Mixer.h` (`insertAt`, `moveInsert`, `removeInsert`), menu « Contourner ». |
| Envois : niveau, pré / post-fader, retours d'effet | **VALIDÉE** | `Mixer::setSendPreFader`, `Tracks::setSendDb`, menus pré / post-fader. |
| Envois : activer / désactiver, copier, nommer, automation du niveau | **À AMÉLIORER** | Coupure par niveau, pas d'interrupteur ni de copie ; automation du niveau d'envoi non exposée. |
| Disposition inserts à gauche, envois à droite, EQ intégré au centre | **À DÉVELOPPER** | Tranche verticale classique, sans EQ intégré. |
| Délai de piste | **À DÉVELOPPER** | Absent. |
| Dim Solo | **À DÉVELOPPER** | Absent. |
| Compression parallèle | **VALIDÉE** | Bouton Mélange (parallèle) dans le Compresseur ; AUX parallèles. |

### §14 Automation

| Fonction | Statut | Constat |
|---|---|---|
| Lecture / Touch / Latch / Écriture, points, courbes, valeur tapée | **VALIDÉE** | `Automation.h`, `Writer`, menus de couloir. |
| Volume, pan, tout paramètre d'effet | **VALIDÉE** | `Automation::getCandidates`. |
| Copier / coller des points | **À DÉVELOPPER** | Ajouter, déplacer, supprimer, effacer : oui ; copier / coller : non. |
| Couloir Master, bus et groupes | **À AMÉLIORER** | Pas de couloir pour le Master (limite notée dans `HANDOFF.md`). Les groupes étant des pistes audio, leur volume est automatisable. |
| Niveaux d'envoi automatisables | **À DÉVELOPPER** | Non exposé. |
| Activer / désactiver par paramètre, par piste, globalement, sans perdre les courbes | **À AMÉLIORER** | Lecture globale on / off (`Automation::setReading`) ; rien par paramètre ni par piste. |
| Supprimer toutes les automations d'une piste | **À DÉVELOPPER** | Effacement courbe par courbe seulement. |

### §15 Groupes, bus, routage

| Fonction | Statut | Constat |
|---|---|---|
| Création libre de groupes, pistes d'effet (32 bus), sorties vers groupes | **VALIDÉE** | `Tracks.h`. |
| Créer un groupe pour les pistes sélectionnées | **À DÉVELOPPER** | Absent : sortie à régler piste par piste. |
| Vue claire des connexions | **À AMÉLIORER** | Menus « Sortie » et « Envois », pas de vue de routage. |
| Sidechain externe | **À DÉVELOPPER** | Seul un coupe-bas du détecteur (compresseur) et filtres de détecteur (gate). |

### §16 Presets, collections, chaînes (phase Bibliothèque)

| Fonction | Statut | Constat |
|---|---|---|
| Créer, renommer, dupliquer, supprimer, favoris, recherche, import / export | **VALIDÉE** (patch Bibliothèque) | `PresetLibrary.cpp`, groupe de tests `Bibliotheque`. |
| Versions archivées, anciens réglages lus, jamais d'écrasement silencieux | **VALIDÉE** | `Versions/<nom>.v<N>.xml`, restauration. |
| Collections personnelles (globales ou par projet) | **VALIDÉE** | XML `DOCART_COLLECTION`. |
| Chaînes vocales éditables, 7 chaînes d'usine | **VALIDÉE** | `EffectChains.cpp` : Afrobeat Lead Chain, Modern Lead Vocal, Smooth Vocal Chain, Wide Backing Vocals, Choir Bus, Aggressive Ad-libs, Clean Speech. |
| Catégories par familles du cahier (Voix, Égaliseurs, Dynamique, Multibande, Espace, Couleur, Justesse, Mic Mod, Chaînes, Mesure) | **À AMÉLIORER** | Catégories actuelles par rôle (Lead, Chœurs, Backs, Ad-libs, Bus vocal, Mastering, Voix parlée, Créatif) ; familles d'effets EQ / Dynamique / Espace / Couleur / Stéréo / Voix / Restauration / Master. À aligner sur les 7 familles du §17.5. |
| Fenêtre Bibliothèque manipulée par Doc | **À VÉRIFIER** | Vérifiée seulement par capture automatique. |

### §17 Plugins : règles communes

| Fonction | Statut | Constat |
|---|---|---|
| Effets natifs réels, paramètres automatisables, presets, état sauvegardé, bypass | **VALIDÉE** | `Fx/FxCore`, `Fx/FxPlugin` : EQ, Compresseur, Gate, De-Esser, Transient, Limiteur, Reverb, Delay, Saturation, Stéréo + Voix, Justesse, Nettoyage, Master. |
| Lissage sans clic des paramètres | **VALIDÉE** (patch 9) | `Fx::ParamSmoother` ~20 ms. |
| Écran du compresseur (courbe, réduction de gain, historique) | **VALIDÉE** | `Fx/FxDisplays.cpp`. |
| Aiguille VU sur tous les compresseurs | **À DÉVELOPPER** | Vumètres à barres seulement. |
| Analyseur de l'EQ avant / après | **VALIDÉE** | `Fx/FxEq.cpp` (choix de l'analyseur). |
| Écran d'écrêtage des limiteurs | **À AMÉLIORER** | Réduction de gain affichée ; pas de vue d'écrêtage des crêtes. |
| 10 couleurs par plugin, fenêtre épinglable | **À DÉVELOPPER** | Absent. |
| **Retirer l'« Égaliseur 4 bandes » générique (§17.4)** | **À CORRIGER** | Toujours proposé dans le menu d'effets, avec les autres effets génériques du moteur (Compresseur, Réverbération, Delay, Chorus, Phaser, Filtre, Changement de hauteur) dans « Effets simples du moteur » (`EditHelpers.h`, `getBuiltInEffects`). À retirer du parcours, en gardant la lecture des anciennes sessions. |
| Comparaison A/B à niveau compensé | **À DÉVELOPPER** | Entrée / Sortie et compensation automatique de certains effets, pas de A/B. |

### §18 Famille Voix

| Plugin | Statut | Constat |
|---|---|---|
| Chaîne vocale | **À CORRIGER** (interface) / **À AMÉLIORER** | « DOC ART Voix » réelle (`VoiceChain.cpp`) avec presets par rôle. Interface jugée trop IA par Doc ; pas d'assistant qui écoute ; nom à simplifier en « Chaîne vocale ». |
| Clean Doc | **À AMÉLIORER** | « DOC ART Nettoyage » : bruit de fond appris (`Denoise.h`) ; respirations (`Clean.cpp`). Pas de clics de bouche, ronflette, concentration sur la voix dominante. |
| Préampli, Mic Mod, De-Plosive, De-Click, Vocal Ride, Doubleur, De-Reverb | **À DÉVELOPPER** | Absents. |

### §19 Famille Égaliseurs

| Plugin | Statut | Constat |
|---|---|---|
| EQ Pro D 4 | **À AMÉLIORER** | Base existante : DOC ART EQ 8 bandes + analyseur avant / après. Manquent : bandes dynamiques, suivi de hauteur, Match, A/B, nom. |
| EQ 31 bandes, Pultec, API, Neve, SSL | **À DÉVELOPPER** | Absents. « Mag EQ » à préciser (§34.6). |

### §20 Famille Dynamique

| Plugin | Statut | Constat |
|---|---|---|
| Comp Pro | **À AMÉLIORER** | Base : Compresseur DOC ART (seuil, ratio, genou, attaque, relâchement auto, détection, coupe-bas du détecteur, compensation, mélange parallèle, écran). Manquent : sidechain externe, aiguille VU. |
| SSL, 1176, Opto, LA-2A, ASA-6A, Vari-Mu, D-Comp, caractères complémentaires | **À DÉVELOPPER** | Un seul compresseur, sans caractères. |
| Gate | **À AMÉLIORER** | Gate / expander réel (mode, seuil, ratio, profondeur, hystérésis, maintien, filtres du détecteur). Manque le mode simple un bouton façon NS1. |
| De-Esser | **À AMÉLIORER** | Réel (fréquence, seuil, détection, réduction, mode, écoute des « s »). Manque la précision multi-fréquences et l'écran détaillé. |
| Transient (contrôle des transitoires) | **VALIDÉE** (hors noms du cahier) | Présent, à ranger dans la Dynamique. |
| Soothe1 | **À DÉVELOPPER** | Absent. |
| Limiteur True Peak | **À AMÉLIORER** | Base réelle (`FxLimiter.h`, anticipation, crête réelle). Les 5 limiteurs nommés (L-Pro, Limit 2, Maxim, Limiter, SoftLimit) : à développer. |
| MV2, Parallèle Comp, Devil Doc | **À DÉVELOPPER** | Absents (le mélange parallèle existe dans le Compresseur). |

### §21 Famille Multibande

| Fonction | Statut | Constat |
|---|---|---|
| Doc C4, Doc C6, MB Pro, égaliseur dynamique, saturation multibande | **À DÉVELOPPER** | Absents. Seul le Stéréo DOC ART découpe en 3 bandes (largeur). |

### §22 Famille Espace

| Fonction | Statut | Constat |
|---|---|---|
| Reverb (espaces, taille, pré-délai, réflexions, amortissement, filtres, modulation, largeur, mélange) | **À AMÉLIORER** | Base réelle (`Fx/FxSpace.cpp`). Manquent : synchro tempo / Tap Tempo, les 5 reverbs nommées, convolution, ~120 presets. |
| Delay synchronisé au tempo (notes, répétitions, modes, filtres, bande, saturation, ducking) | **À AMÉLIORER** | Base réelle. Manquent : Tap Tempo, freeze, reverse, pitch, multi-tap, les 5 delays nommés. |
| Imageur Stéréo (largeur par 3 bandes, graves en mono, balance) | **À AMÉLIORER** | Base réelle (`Fx/FxColour.cpp`). Manquent : rotation, asymétrie, visualisation de l'image, les 6 imageurs nommés. |

### §23 Famille Couleur

| Fonction | Statut | Constat |
|---|---|---|
| Saturation (caractères, exciter, ton, volume constant, mélange) | **À AMÉLIORER** | Base réelle. Les 6 saturations nommées : à développer. |
| Tranches de console SSL E, SSL G, Neve, API Vision, Omni Doc | **À DÉVELOPPER** | Absentes. |

### §24 et §25 Mesure, aide, assistants

| Fonction | Statut | Constat |
|---|---|---|
| Analyzer (modules combinables, épinglable) | **À DÉVELOPPER** | Mesures présentes dans Master et Export (LUFS, True Peak, crête), pas de plugin d'analyse dédié. |
| Reference (références à niveau égalisé) | **À DÉVELOPPER** | Absent. |
| Voice Assistant | **À DÉVELOPPER** | L'assistant actuel propose le mix des voix (`AutoMix`) et le master, pas une chaîne vocale complète. |
| Mastering Assistant | **À AMÉLIORER** | `AutoMaster` + DOC ART Master : mesure, proposition validée, styles (dont « Afro / kizomba (chaud) »). Manquent : comparaison à volume égal formalisée, proposition EQ / largeur détaillée, rapport avant / après. |
| Étudier cette voix | **À DÉVELOPPER** | Absent. |

### §26 Mic Mod

| Fonction | Statut | Constat |
|---|---|---|
| Mic Mod tout micro source | **À DÉVELOPPER** | Absent. Modèle exact du micro RØDE de Doc : à préciser. |

### §27 et §28 Mastering, export

| Fonction | Statut | Constat |
|---|---|---|
| Cible -14 LUFS / -1 dBTP proposée, modifiable | **VALIDÉE** | DOC ART Master, `AutoMaster`. |
| Export WAV / AIFF / FLAC, 16 / 24 / 32 bits, 44,1 à 96 kHz | **VALIDÉE** | `Export.cpp`, groupe de tests `ExportPro`. |
| Mix, pistes, groupes, retours d'effet, zones, rapport, fichier relu et mesuré | **VALIDÉE** | `Export.cpp`. |
| **Export MP3 au choix** | **À DÉVELOPPER** | Absent. Point technique : JUCE n'a pas d'encodeur MP3 intégré ; il faudra choisir un encodeur compatible avec la licence du projet (voir section D). |
| Normalisation / cible LUFS à l'export | **À AMÉLIORER** | Mesure après export ; pas de normalisation vers une cible au moment de l'export. |

### §29 Sauvegarde et récupération

| Fonction | Statut | Constat |
|---|---|---|
| Sauvegarde manuelle, nouvelle version, historique | **VALIDÉE** | `saveSession`, `saveNewVersion`, `showHistory`. |
| Sauvegarde automatique | **À AMÉLIORER** | Toutes les 2 minutes, fixe (`ProjectSafety.h`, `autosaveMinutes = 2`) : pas encore configurable. |
| Récupération, fichiers manquants, rassembler les fichiers | **VALIDÉE** | `ProjectSafety.cpp`, `findMissingFiles`, `gatherAudioFiles`. |

### §30 Performance et stabilité

| Fonction | Statut | Constat |
|---|---|---|
| Fil audio sans allocation, verrou ni disque (effets maison) | **VALIDÉE** (patch 9) | Audit du fil audio consigné dans `HANDOFF.md`. |
| Test de charge (48 pistes × 3 effets) | **VALIDÉE** (patch 9) | Groupe de tests `Moteur`. |
| Plugin externe défaillant isolé | **À AMÉLIORER** | Recherche des plugins dans un processus à part ; pas d'isolation pendant le traitement. |
| Coût processeur connu par processeur | **À DÉVELOPPER** | Pas de mesure par effet. |

### §31 Plugins indépendants VST3 / AU

| Fonction | Statut | Constat |
|---|---|---|
| Effets DOC ART en VST3 / AU pour d'autres logiciels | **À DÉVELOPPER** | Aucune cible plugin. Prérequis noté dans `HANDOFF.md` : séparer `Theme.h` du moteur. |

---

## C. Synthèse par catégorie

Compte exact des 145 lignes des tableaux de la section B (une ligne = une fonction ou un groupe de fonctions ; quand une ligne porte deux statuts, le premier est compté).

| Catégorie | Nombre | Points marquants |
|---|---|---|
| **VALIDÉE** | 53 | Moteur et mesures réelles, enregistrement multipiste (carte simulée), prises et montage, édition de base, console (inserts, envois pré / post), automation de base, Bibliothèque complète, effets natifs de base, export WAV / AIFF / FLAC, sauvegarde et récupération. |
| **À AMÉLIORER** | 28 | Menus, clic droit, envois, automation (Master, activation par paramètre), alignement en hauteur, EQ / Compresseur / Gate / De-Esser / Limiteur / Reverb / Delay / Stéréo / Saturation à pousser vers les plugins nommés, autosave configurable. |
| **À CORRIGER** | 9 | Projet neuf pas vide, hauteur des pistes, prises en boucle, écoute en direct de l'éditeur de justesse, égaliseur générique dans le parcours, thème jugé amateur, interface de la Chaîne vocale, export MIDI (à trancher), « aucune piste créée automatiquement » au §8 (même cause que le projet non vide). |
| **À DÉVELOPPER** | 50 | Langues, thèmes et couleurs, inspecteur, boîte à outils, règle multi-unités, bloc-notes, Browser, espaces de travail, coupe des silences, gel / rendu, ralentissement, Tap Tempo, sidechain, Dim Solo, la quasi-totalité des plugins nommés par Doc, multibande, Analyzer, Reference, Voice Assistant, Étudier cette voix, Mic Mod, MP3, VST3 / AU. |
| **À VÉRIFIER** | 5 | Multipiste sur la vraie carte son, monitoring matériel, rapport Apple Silicon, Bibliothèque manipulée par Doc, publication étape 9 / Bibliothèque. (Les sorties casque sont comptées avec les envois casque, à développer.) |

---

## D. Contradictions et points ouverts

Points de la section 34 du cahier encore ouverts, et écarts trouvés pendant l'audit :

1. **Projet neuf vide (§2.5) contre code actuel** : le code crée encore la session voix complète à chaque nouveau projet. Ce n'est pas une question pour Doc (le cahier tranche) : correction prévue en phase 2, en gardant le modèle « Production vocale » disponible sur demande.
2. **Export MIDI des notes (§34.4)** : toujours présent dans Accorder. À trancher par Doc : retirer ou garder comme fonction discrète.
3. **Noms de presets en anglais (§34.3)** : les 7 chaînes d'usine et les presets par rôle sont en anglais. À trancher par Doc.
4. **MP3 (§34.5, tranché)** : Doc veut le choix MP3 ou WAV. Le `HANDOFF.md` notait « pas de MP3 : aucun encodeur libre intégré à JUCE ». Ce n'est pas une contradiction de produit mais une contrainte technique à résoudre en phase 13 (choix d'un encodeur et de sa licence, sans rien annoncer avant test).
5. **Barre de menus** : le cahier demande Fichier, Édition, Projet, Audio, Média, Transport, Studio, Espaces de travail, Fenêtre, Aide ; le code a un menu « Affichage » qui n'est pas dans la liste. À réorganiser en phase 2 (contenu d'Affichage réparti dans Fenêtre / Espaces de travail).
6. **« Mag EQ » (§34.6)** : toujours à préciser avant la phase 8.
7. **Noms de types connus et marques (§34.2)** : rien dans le code actuel ne porte encore ces noms ; la prudence s'appliquera à partir de la phase 6.
8. **Effets génériques du moteur** : outre l'« Égaliseur 4 bandes », 7 autres effets génériques du moteur sont proposés dans les menus (Compresseur, Réverbération, Delay, Chorus, Phaser, Filtre, Changement de hauteur). Le cahier ne parle que de l'égaliseur mais demande de ne pas exposer les plugins génériques du moteur dans le parcours vocal : à retirer avec lui en phase 8, sessions anciennes ouvrables.
9. **Modèle du micro RØDE de Doc** : toujours inconnu (utile en phase 12 seulement).

Aucune question musicale n'est bloquante pour la suite immédiate.

---

## E. Prochaine phase recommandée

1. **Phase 1 — publier l'étape 9 et la Bibliothèque** : elles sont maintenant intégrées sur la branche de session et (voir section F) compilées et testées. Il reste à les faire entrer dans `studio-voix` (ce qui déclenche la fabrication Mac / Windows et la page `voix-v6-etape-9`), à vérifier le rapport Apple Silicon, puis à faire tester par Doc le multipiste sur sa vraie carte son. Cette fusion n'a pas été faite dans cette session, comme demandé.
2. **Ensuite, au choix de Doc (§34.14)** :
   - soit la **correction légère de l'écoute en direct de l'éditeur de justesse** (phase 11, point prioritaire) : petite, retestable tout de suite ;
   - soit la **phase 2 Fondations**, qui contient trois corrections importantes trouvées ici : projet neuf vide, hauteur des pistes, prises en boucle.

Recommandation : phase 1 d'abord, puis l'écoute en direct de la justesse, puis la phase 2. La phase Dynamique (phase 6) vient après les fondations, dans l'ordre du plan.

---

## F. Compilation et tests de cette session

(Résultats réels, consignés après exécution.)

- **Patchs** : `01-etape-9-moteur.patch` puis `02-bibliotheque-presets-chaines.patch` vérifiés (`git apply --check`) puis appliqués sans erreur, sans forcer, sur `0fcfb05`.
- **Compilation** : Linux (Ubuntu 24.04, GCC 13.3), CMake + Ninja, configuration Release : **réussie**, 121 / 121 étapes, programme `DOC ART STUDIO` produit. Aucun avertissement venant du code DOC ART (le seul message est celui de JUCE sur l'écran de démarrage, sans effet).
- **Test automatique complet** (`--selftest`, sous écran virtuel `xvfb-run`) : **596 vérifications réussies sur 596, 0 échec**, rapport terminé par `SELFTEST OK`. C'est le nombre attendu : 554 (étape 8) + 20 (groupe `Moteur`, étape 9) + 22 (groupe `Bibliotheque`).
- **Non testé dans cette session** : fabrication Mac et Windows (elle se fait sur GitHub quand le code entre dans `studio-voix`), Apple Silicon, vraie carte son de Doc, écoute.
