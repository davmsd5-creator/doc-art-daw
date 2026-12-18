# DOC ART STUDIO — Document de passation technique (HANDOFF)

Dernière mise à jour : 17 décembre 2026, phase Bibliothèque (presets, collections, chaînes vocales) terminée en local, après l'étape 9 (moteur). Étape 9 et phase Bibliothèque en attente de publication GitHub (accès en écriture bloqué, voir section 3).
Dépôt : `github.com/davmsd5-creator/doc-art-daw`, branche de travail **`studio-voix`** (toutes les versions V1 à V6 y sont).

> À lire en entier avant de toucher au code. Les sections 0 et 4 évitent les erreurs qui ont déjà coûté cher.

---

## 0. Contexte et règles de travail (à respecter)

- **Le propriétaire** : DOC ART (ALEM'MBE DAVID MASUDI), artiste musicien, ingénieur du son, **débutant en développement**, sur **Mac** (il teste aussi sous Windows). Il ne compile pas lui-même : il télécharge les versions fabriquées par GitHub Actions (pages « Releases »).
- **Le projet** : DOC ART STUDIO, un studio d'enregistrement (DAW) **centré sur la voix**, inspiré de Cubase **sans le copier** (aucun code, image ou ressource propriétaire de Cubase). À ne pas confondre avec **DOC DJ STUDIO** (autre projet, autre dépôt).
- **Consignes permanentes du propriétaire** :
  - Aller **jusqu'à la dernière étape** de la feuille de route **sans lui demander s'il faut continuer**.
  - Tout est **réellement fonctionnel** : pas de maquette, pas de bouton décoratif. Une fonctionnalité n'est « terminée » qu'une fois **codée, compilée et vérifiée par un test automatique**.
  - **Aucune régression** : ne jamais retirer ni dégrader une fonction des versions précédentes ; garder la compatibilité des projets existants (`.docart`).
  - Pas de modules en double qui font la même chose ; architecture propre.
  - Pas d'instruments virtuels ni de MIDI pour l'instant (enregistrement, édition, mixage de voix).
  - **Tout en français** : textes de l'interface, messages, notes de version, messages de commit (« V6, étape 8 : … »).
  - Quand il demande du code, il veut les **fichiers complets**, jamais des morceaux à remplacer.
- **Travail autonome** : choisir la solution la plus fiable, compiler souvent, lancer les tests, corriger, puis publier (commit + push → la CI fabrique Mac et Windows et crée la page de version).

---

## 1. Stack technique & architecture

### Technologies

| Élément | Choix |
|---|---|
| Langage | **C++20** |
| Fabrication | **CMake ≥ 3.22** + **Ninja** (ccache conseillé) |
| Moteur audio | **Tracktion Engine** (sous-module `libs/tracktion_engine`, branche `develop`, commit `a0d03c5`), **corrigé à la configuration** par `cmake/CorrectionsMoteur.cmake` |
| Framework | **JUCE 8** (livré dans le sous-module : `libs/tracktion_engine/modules/juce`) : interface, audio, formats, hébergement de plugins |
| Formats audio | JUCE : lecture WAV, AIFF, FLAC, OGG (+ CoreAudio sur Mac) ; écriture **WAV, AIFF, FLAC** (pas de MP3 : aucun encodeur libre intégré) |
| Plugins externes | **VST3** (Mac, Windows) et **AU** (Mac) via `te::ExternalPlugin` ; recherche des plugins dans un processus à part |
| Traitement du signal maison | effets DOC ART (`Source/Fx/`), loudness ITU-R BS.1770 (`Loudness`), PSOLA (`Psola.h`), analyse tempo / tonalité, alignement, débruitage, détection des respirations |
| Interface | composants JUCE, thème maison (`Theme.h`), textes français avec le suffixe `_fr` |
| Vidéo / encodage | aucun (projet 100 % audio) |
| CI / livraison | **GitHub Actions** (`.github/workflows/build.yml`) : Mac universel (runner `macos-15-intel`), Windows, test sur Mac Apple Silicon (`macos-14`) ; test automatique ; page de version créée avec les fichiers à télécharger |

### Arborescence commentée

```
doc-art-daw/
├── CMakeLists.txt              Cible « DocArtStudio » (juce_add_gui_app) : LISTE DE TOUTES LES SOURCES (ajouter chaque nouveau .cpp ici)
├── cmake/CorrectionsMoteur.cmake  Corrections appliquées au code de Tracktion Engine à la configuration (marquées « DOCART » dans le moteur)
├── libs/tracktion_engine/      Sous-module Tracktion Engine (+ JUCE). NE JAMAIS COMMITER ses modifications (voir section 4)
├── Resources/                  Icônes et ressources
├── docs/AUDIT-V5.md            Audit de la V5 (V6, étape 1)
├── README.md                   Présentation + feuille de route (V1 à V6), à tenir à jour à chaque étape
├── HANDOFF.md                  Ce document
├── .github/
│   ├── workflows/build.yml     Fabrication Mac / Windows / test Apple Silicon, test automatique, page de version
│   ├── etape.env               RELEASE_TAG et RELEASE_TITLE de la page de version de l'étape en cours
│   └── release-notes.md        Texte de la page de version (en français, pour le propriétaire)
└── Source/
    ├── Main.cpp                Démarrage de l'application, gestionnaire de commandes, chargement des raccourcis
    ├── MainComponent.h/.cpp    Fenêtre principale : menus (Fichier, Édition, Projet, Transport, Studio), commandes,
    │                           ouverture / fermeture des sessions (setEdit / closeEdit), sauvegarde automatique,
    │                           récupération après incident, fenêtre Exporter, lancement du test automatique
    ├── Commands.h              Identifiants des commandes (CommandIDs)
    ├── EngineSetup.h           Création du moteur, AppSettings (réglages de l'appli), traductions françaises de JUCE
    ├── StartScreen.h           Écran d'accueil
    ├── TransportBar.h          Barre de transport (dont l'indicateur processeur / décrochages)
    ├── EngineMonitor.h         Surveillance du moteur : charge, décrochages, tampon, latence (étape 9)
    ├── Theme.h, DocArtCommon.h, FrenchText.h (suffixe _fr), Dialogs.h, AddTrackDialog.h, InputMeter.h
    ├── EditHelpers.h           Outils communs : insertAudioFile, formatTime, couleurs, menus d'effets par catégorie, chemins du projet
    ├── EditViewState.h         État de l'affichage (zoom, hauteurs des pistes, couloirs d'automation)
    ├── ArrangeView.h/.cpp      Fenêtre de montage : en-têtes de pistes, clips, couloirs de prises, couloirs d'automation,
    │                           règle (repères, boucle), souris
    ├── VocalSession.h/.cpp     Session voix toute prête (Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix), rôles
    ├── Tracks.h/.cpp           Pistes : ajouter / supprimer / dupliquer, groupes, pistes d'effet (bus aux), envois, dossiers, sorties
    ├── Lanes.h/.cpp            Couloirs de prises et montage (comping), fondus enchaînés aux raccords, corbeille des prises
    ├── ClipEdit.h/.cpp         Édition des clips (scinder, déplacer, fondus, volume, coller...)
    ├── Sections.h/.cpp         Sections (couplet, refrain...) sous la règle
    ├── Markers.h/.cpp          Repères
    ├── Mixer.h, MixerView.h/.cpp  Console (inserts, envois, faders, chaînes d'effets, réglages des plugins)
    ├── Automation.h/.cpp       Couloirs d'automation, modes Lecture / Touch / Latch / Écriture, enregistreur (Writer)
    ├── Fx/                     Effets DOC ART natifs : FxCore, FxPlugin (NativePlugin, DOCART_NATIVE_PLUGIN), FxEffects
    │                           (EQ, Compresseur, Gate, De-Esser, Transient, Limiteur, Reverb, Delay, Saturation, Stéréo),
    │                           FxEq, FxDynamics, FxSpace, FxColour, FxUi, FxDisplays, FxDsp, FxLimiter
    ├── VoiceChain (DOC ART Voix), PitchCorrect (DOC ART Justesse), Tuning (fenêtre Accorder), Psola.h,
    │   Align (aligner les doublures), Clean (respirations), Denoise (DOC ART Nettoyage), BeatAnalysis (tempo, tonalité),
    │   AutoMix (mix proposé), AutoMaster + Master (DOC ART Master), Loudness (LUFS, True Peak)
    ├── Presets.h/.cpp          « Mes réglages » des effets DOC ART et des plugins externes (état complet), .vstpreset
    ├── EffectChains.h/.cpp     Chaînes d'effets, catégories des plugins, plugins introuvables
    ├── Export.h/.cpp           Export (mix, pistes, groupes, retours d'effet, formats, zones, rapport) + fenêtre Exporter
    ├── ProjectSafety.h/.cpp    Sauvegarde automatique, témoin de session ouverte, fichiers manquants, rassembler les fichiers
    ├── HistoryPanel.h/.cpp     Fenêtre « Historique des modifications »
    ├── Shortcuts.h/.cpp        Raccourcis clavier personnalisables
    └── SelfTest.cpp, SelfTestKit.h, SelfTest*.cpp   Test automatique intégré (`--selftest <dossier>`), un fichier par domaine
```

### Principes d'architecture

- **Le moteur (Tracktion Engine) est la seule source de vérité** : pistes, clips, plugins, automation, repères vivent dans le `te::Edit` (ValueTree) et sont enregistrés dans le fichier `.docart`. Les données propres à DOC ART sont des **propriétés du ValueTree** préfixées `docart…` (ex. `docartAutomationLanes`, `docartCompFade`, `docartXfIn`, enfant `DOCART_TRASH`).
- **Tout passe par l'annulation** (UndoManager de l'Edit). Une action utilisateur = une transaction (`beginNewTransaction`).
- **Les rendus se font dans une copie de l'Edit** (export, master, analyse) : la session ouverte n'est jamais modifiée.
- **Les effets DOC ART** partagent une base commune (`Fx/FxCore`, `Fx/FxPlugin`) : paramètres automatisables, préréglages d'usine et « mes réglages », contournement, Entrée / Sortie (paramètres `in` / `out`, -24 à +24 dB), même fenêtre.
- **Ordre des effets d'une piste** (comme Cubase) : [retour d'effet] inserts 1 à 8, [volume / panoramique], [envois post-fader], [vumètre].
- **Groupes** = pistes audio dans lesquelles d'autres pistes « sortent » (`TrackOutput::setOutputToTrack`). **Pistes d'effet** = pistes audio avec un `AuxReturnPlugin` (un bus) ; les envois sont des `AuxSendPlugin`. **Dossiers** = `FolderTrack` non submix (rangement seulement).

---

## 2. Ce qui est terminé et fonctionnel (implémenté et testé)

Détail complet pour l'utilisateur dans `README.md`. Résumé :

- **V1 – le studio** : session voix toute prête, enregistrement (armer, retour casque, décompte, métronome), boucle façon Cubase (corrigée dans le moteur), couloirs de prises et montage, pistes illimitées (mono, stéréo, groupe, effet, dossier), édition des clips, sections, console (8 inserts, envois, M/S/R, vumètres, recherche des plugins à part), export WAV.
- **V2 – la voix** : DOC ART Voix (chaîne voix), DOC ART Justesse (correction en direct), « mes réglages ».
- **V3 – les notes** : fenêtre Accorder (façon VariAudio), retouche des notes (PSOLA), harmonies et export MIDI des notes.
- **V4 – nettoyer** : aligner les doublures, respirations, DOC ART Nettoyage.
- **V5 – produire** : tempo et tonalité du beat, mix des voix proposé, master pour le streaming (-14 LUFS, -1 dBTP).
- **V6 – DAW pro** (étapes terminées) :
  1. Audit (`docs/AUDIT-V5.md`).
  2. Architecture des effets + DOC ART EQ.
  3. Dynamique (Compresseur, Gate, De-Esser, Transient, Limiteur), espace et couleur (Reverb, Delay, Saturation, Stéréo).
  4. Automation (volume, pan, tout paramètre d'effet ; Lecture / Touch / Latch / Écriture).
  5. Prises et édition : vrais fondus enchaînés aux raccords, récupérer une prise supprimée, repères, décalage fin, raccourcis personnalisables.
  6. Plugins externes : catégories, chaînes d'effets, réglages VST3 / AU, plugins introuvables.
  7. Projet : sauvegarde automatique, récupération après incident, historique, fichiers manquants, rassembler, nouvelle version.
  8. **Export pro** : groupes et retours d'effet exportés seuls, WAV / AIFF / FLAC, 16 / 24 / 32 bits flottant, 44,1 à 96 kHz, mix sans les effets du Master, zones entre repères, dossier à part, mesure des niveaux et rapport d'export.
  9. **Moteur** (voir section 3) : indicateur processeur / décrochages dans la barre de transport, tampon et latence affichés (fenêtre Carte son + barre d'état), lissage de tous les paramètres des effets DOC ART (~20 ms), enregistrement multipiste et test de charge (48 pistes, 144 effets) vérifiés par le test automatique.

**Tests** : le test automatique complet (`--selftest`) compte **574 vérifications** (554 à l'étape 8, + 20 à l'étape 9, groupe `Moteur`), toutes « OK » en local (Linux, 17/12/2026). La CI l'exécute sur Windows et Mac à chaque version. Une vérification « [ECHEC] » fait échouer la fabrication (le rapport doit finir par `SELFTEST OK`).

---

## 3. État actuel & travaux en cours

### Où en est la branche `studio-voix`

| Commit | Contenu | État CI |
|---|---|---|
| `fb88bdf` | Correctif Mac (barre de menus qui retenait une piste) | V6.5 : Windows ✔, Mac ✔ (page `voix-v6-etape-5`) |
| `2ee9b54` | V6, étape 6 : plugins externes | Windows ✔, Mac ✔ (page `voix-v6-etape-6`, 34 fichiers) |
| `fd012c1` | V6, étape 7 : sécurité des projets | poussé avec l'étape 8 (sa page n'est pas fabriquée à part : l'étape 8 la contient) |
| `1d308e8` + `0fcfb05` | V6, étape 8 : export pro + HANDOFF | page `voix-v6-etape-8` publiée le 13/12/2026, CI Mac/Windows verte (vérifié le 17/12) |
| `42be33f` | V6, étape 9 : moteur | **local seulement** : push refusé (app GitHub en lecture seule, 403), pas de CI ni de page `voix-v6-etape-9` pour l'instant ; patch de secours hors dépôt |
| phase Bibliothèque | Presets centraux, collections, chaînes vocales (§15, §21, §24) | **local seulement**, même blocage ; `.github/etape.env` inchangé tant que l'étape 9 n'est pas publiée |

### Étape 8 (export pro) — ce qui a été fait

Fichiers modifiés : `Source/Export.h`, `Source/Export.cpp`, `Source/MainComponent.cpp` (message de fin d'export), `Source/SelfTest.cpp`, `Source/SelfTestKit.h`, `CMakeLists.txt` ; nouveau : `Source/SelfTestExportPro.cpp` (groupe de tests `ExportPro`, 27 vérifications).

Logique (dans `Export.cpp`) :
- `Export::Options` : `fileType` (wav, aiff, flac), `bitDepth` (16 avec dither, 24, 32 flottant en WAV seulement), `sampleRate` (44100, 48000, 88200, 96000), `mixMasterEffects` (faux = les inserts du Master sont éteints dans la copie, le volume du Master reste), `Range::markers` (`markerFrom` → `markerTo`, ou jusqu'à la fin), `ownFolder` (sous-dossier « nom - AAAA-MM-JJ HHhMM »), `writeReport`.
- **Pistes séparées, groupes, retours d'effet** : `getStemCandidates` / `getStemKind` / `getStemLabel`. `planStem (piste)` calcule les pistes à rendre : la piste (ses entrées viennent avec elle), et pour un **retour d'effet**, le « haut » du chemin de chaque piste qui lui envoie du son (celle qui va au Master).
- **Pièges résolus** :
  - Le rendu de Tracktion (`createNodeForEdit (Edit&, …)`) additionne **toutes les pistes autorisées qui ne sortent pas dans une autre piste**, quelle que soit leur sortie : `setOutputToNone()` ne coupe donc rien au rendu. Pour n'entendre que le retour d'effet, `Job::prepareStem` ajoute **à la fin des effets** des pistes « hautes » un `VolumeAndPanPlugin` à -100 dB (après les envois), retiré par `Job::restoreStem` après le rendu.
  - Les pistes séparées sont rendues l'une après l'autre dans **la même copie** : chaque rendu modifie les sorties / coupures, puis `restoreStem` remet tout comme avant (sinon « Lead » exportée seule sortait ensuite de son groupe).
- **Après l'export** : chaque fichier est mesuré dans un fil à part (`Loudness::analyseFile` : LUFS intégré, True Peak, crête, durée), puis `Rapport d'export.txt` est écrit dans le dossier (réglages, zone, format, chaque fichier, ce qu'il contient, ses niveaux, avertissements > 0 dBTP ou > -1 dBTP pour le mix). Le résumé (« Mix : -14,0 LUFS, crête vraie -1,0 dBTP ») s'affiche dans la fenêtre et dans le message de fin.
- **Fenêtre Exporter** (680 × 720) : mix avec / sans les effets du Master, liste des pistes + groupes + retours d'effet avec « Tout » / « Aucune », zones (tout, boucle, sections, d'un repère au suivant), format / résolution / fréquence, dossier à part, rapport. Réglages gardés dans AppSettings (`exportType`, `exportMixMaster`, `exportOwnFolder`, `exportReport`, `exportSampleRate`…).

### Étape 9 (moteur) — ce qui a été fait

Nouveau : `Source/EngineMonitor.h` (lecture seule, fil interface : charge CPU, décrochages `getXRunCount()`, tampon, latences entrée/sortie/aller-retour en ms, textes français avec virgule) et `Source/SelfTestEngine.cpp` (groupe `Moteur`, 20 vérifications). Modifiés : `TransportBar.h` (case PROCESSEUR cliquable → Carte son, rouge si décrochages ou CPU ≥ 85 %, compteur remis à zéro quand la carte change ; seuils de compacité relevés pour lui laisser la place à 1440 px), `Dialogs.h` (détail tampon/latence dans la fenêtre Carte son, rafraîchi 2×/s ; latence + décrochages dans la barre d'état), `Fx/FxCore.h` + `Fx/FxPlugin.*` (lissage `Fx::ParamSmoother` ~20 ms de tous les paramètres continus des effets DOC ART dans `applyToBuffer` ; les choix restent instantanés ; initialisé à la valeur courante dans `initialise`), `MainComponent.h/.cpp` (branchement moteur → barre de transport, `reopenSessionForTest()` pour les tests), `CMakeLists.txt`, `.github/workflows/build.yml` (job Apple Silicon : `macos-latest` au lieu de `macos-14`, toujours `continue-on-error`).

Vérifications du groupe `Moteur` : instantané moteur et textes, conversion échantillons→ms, réponse du lissage (0,63 à 20 ms, sans dépassement), **enregistrement simultané de 4 pistes sur 4 entrées** (carte simulée portée à 8 entrées, session rouverte, fréquences et niveaux mesurés par piste), **charge** : 48 pistes × 3 effets DOC ART (EQ, Compresseur, Gate), lecture de 2 s mesurée (tête de lecture du graphe, délai de préparation avant de pomper l'audio) et rendu du mix de 3 s mesuré, capture `capture-moteur.png`.

Correctif trouvé pendant l'étape 9 (plantage intermittent du test complet, backtrace gdb) : les minuteurs de DOC ART Justesse et des effets à tempo lisaient la session même après sa fermeture (plugin gardé en vie par une copie d'export ou l'historique). Ils ne tournent plus que pendant que le plugin est initialisé (`initialise`/`deinitialise`).

Audit fil audio (étape 9) : aucune allocation, aucun verrou, aucun accès fichier dans les `applyToBuffer` maison (Voix, Justesse, Nettoyage, Master, effets DOC ART) ; analyses et chargements tournent sur des fils à part (`Thread::launch`, worker d'Accorder, export). Rien à corriger de ce côté.

### Phase Bibliothèque (presets, collections, chaînes vocales) — ce qui a été fait

Cahier des charges V6 §15 (moteur central de presets), §21 (Vocal Chain Manager), §24 (Personal Preset Collections), en étendant l'existant (`Presets` « mes réglages », `EffectChains` étape 6), sans casser les anciens fichiers ni les sessions `.docart`. **Local seulement** (même blocage GitHub que l'étape 9) ; test complet **596/596, SELFTEST OK** (574 avant, +22 vérifications du groupe `Bibliotheque`, capture `capture-bibliotheque.png` vérifiée à l'œil).

Nouveau : `Source/PresetLibrary.h/.cpp` (moteur central + collections + fenêtre Bibliothèque) et `Source/SelfTestLibrary.cpp` (groupe `Bibliotheque`). Modifiés : `EffectChains.h/.cpp`, `Presets.h/.cpp` (barre de réglages : favoris, catégories, gérer), `MixerView.h/.cpp` (menu Chaînes enrichi), `MainComponent.h/.cpp` + `Commands.h` (Studio > Bibliothèque), `Fx/FxDynamics.cpp` et `VoiceChain.cpp` (presets d'usine par rôle vocal), `SelfTest.cpp`/`SelfTestKit.h`, `SelfTestPlugins.cpp` (noms simples), `CMakeLists.txt`.

- **Presets (§15)** : métadonnées ajoutées au XML `DOCART_REGLAGE` existant (`category`, `favourite`, `version`, `created`, `modified`) ; anciens fichiers sans métadonnées lus tels quels (catégorie vide, version 1). Catégories Lead, Chœurs, Backs, Ad-libs, Bus vocal, Mastering, Voix parlée, Créatif. Recherche, filtre catégorie/favoris/effet, renommage, duplication (la copie n'hérite pas du favori), suppression avec confirmation dans l'interface, import/export XML validé. Réenregistrer archive l'ancienne version dans `Versions/<nom>.v<N>.xml` à côté du preset ; retour à une version possible (l'actuelle est archivée avant restauration). Paramètres réels sauvegardés (état complet pour VST3/AU via `Presets`).
- **Collections (§24)** : dossier `Collections` sous la racine des presets, XML `DOCART_COLLECTION`, items (effet + nom + usine ou non). Création, renommage, duplication, suppression avec confirmation, favori, catégorie, recherche, versions archivées comme les presets, collections globales ou **par projet** (attribut `project` : visibles seulement dans ce projet, les globales partout). L'export embarque le XML réel des presets utilisateur ; l'import restaure collection **et** presets (versions existantes archivées). Un preset, une collection et une chaîne restent trois choses distinctes.
- **Chaînes vocales (§21)** : `EffectChains` étendu (catégorie par rôle, favori, renommage, duplication, import/export, versions, réorganisation et contournement d'un effet **dans la chaîne enregistrée**, comparaison lisible : effets, ordre, nombre de réglages différents à position égale, `id` ignoré). 7 chaînes d'usine avec effets natifs et états réels : Afrobeat Lead Chain, Modern Lead Vocal, Smooth Vocal Chain, Wide Backing Vocals, Choir Bus, Aggressive Ad-libs, Clean Speech. Chargement sur la piste sélectionnée (remplacer/ajouter), Annuler pour revenir, aucune modification sans geste de l'utilisateur.
- **Presets d'usine par rôle** : compresseur (Modern Lead, Afrobeat Lead, Smooth Lead, Choir Compression, Harmony Control, Soft/Present Backings, Aggressive/Smooth Ad-libs, Vocal Glue, Vocal Density, Clean Speech, Podcast Voice, Parallel Vocal Punch, Afrobeat Vocal Density) et Voix (Afrobeat/Modern/Smooth Lead, Choir Compression, Soft Backings, Aggressive Ad-libs, Clean Speech), mêmes valeurs dans la bibliothèque centrale et dans les fenêtres des effets, éditables comme les autres.
- **Noms simples à l'affichage** dans les descriptions de chaînes et la Bibliothèque (Voix, Compresseur, EQ, Reverb…) ; identifiants internes inchangés (`docartVoix`, `docartComp`…), sessions compatibles.
- Pièges de cette phase : un littéral accentué passé à `replaceWithText` sans `_fr` écrit du mojibake dans le fichier (et un XML sans déclaration d'encodage est relu de travers) ; `ninja -j 4` peut être tué par manque de mémoire sur la VM de développement, compiler en `-j 2` ; dans un test qui rouvre la session, libérer les `Ptr` de pistes/plugins de l'ancienne session avant la réouverture, sinon plantage à la fermeture.

---

## 4. Bugs connus, contraintes techniques et pièges à éviter

### Pièges (déjà rencontrés, coûteux)
1. **Ne jamais commiter `libs/tracktion_engine`** : le sous-module est modifié **à la configuration** par `cmake/CorrectionsMoteur.cmake` (il apparaît « m libs/tracktion_engine » dans `git status` : c'est normal). Utiliser `git add Source CMakeLists.txt README.md …`, jamais `git add -A` à la racine sans vérifier. Si une correction ne s'applique plus (moteur mis à jour), la configuration s'arrête avec un message : adapter `CorrectionsMoteur.cmake`, pas le sous-module.
2. **Barre de menus macOS** : elle garde les `PopupMenu` (et leurs lambdas) en vie. Une lambda de menu ne doit **jamais capturer un `te::Track::Ptr` ni un pointeur brut vers l'Edit** (plantage à la réouverture d'une session). Capturer `juce::Component::SafePointer<MainComponent>` + `te::EditItemID`, et retrouver la piste au clic. Un test garde-fou existe (« pl0 »).
3. **Textes non ASCII** : tout littéral avec accents, « », etc. doit porter le suffixe **`_fr`** (`"Écrire"_fr`), sinon il s'affiche en mojibake (« Ã  »). Vérifier les captures du test.
4. **CI et `build.yml`** : GitHub refuse (403) de créer la page de version d'un commit qui modifie `build.yml` si un commit plus récent est poussé pendant sa fabrication → après un commit qui touche `build.yml`, attendre la fin de sa fabrication avant de pousser à nouveau. La concurrence est `cancel-in-progress: false` : un push pendant une fabrication met le suivant en attente (un troisième push remplace celui en attente).
5. **Test sur Mac Apple Silicon (job « Test sur Mac Apple Silicon », `needs: mac`)** : `macos-15` puis `macos-14` n'ont jamais produit de rapport (étapes 6 à 8 : machine non attribuée, job annulé sans démarrer). La version Mac **universelle** (arm64 + x86_64) est fabriquée et testée sur `macos-15-intel` ; elle n'est donc **pas encore testée automatiquement sur une puce M**. À l'étape 9, le job est passé sur `macos-latest` (image arm64 courante), toujours facultatif (`continue-on-error`) : vérifier si un rapport `Test-Mac-Apple-Silicon.txt` apparaît enfin sur la page de l'étape 9.
6. **Rendu Tracktion** : voir section 3 (sortie « none » ignorée au rendu ; entrées des groupes ajoutées automatiquement même si non autorisées).
7. **Automation** : pendant la lecture, les valeurs automatisées sont écrites dans l'état des plugins de façon asynchrone ; `ArrangeView` ignore les changements de propriétés des plugins sauf `busNum` / `enabled` (sinon redessin permanent). En mode Écriture, Tracktion passe la piste en Latch à la fin.
8. **Couloirs de prises** : les fondus enchaînés sont de petits clips cachés (« crossfade clips ») ; `Lanes::audioClips()` et `ClipEdit::isEditable` les excluent ; toute opération de montage commence par `removeCrossfades` et finit par `tidy` (qui les recrée).
9. **Réglages de l'appli partagés avec les tests** : le test automatique utilise les vrais réglages (`AppSettings`, dossier « DOC ART STUDIO ») : un test qui change un réglage doit le remettre (ou ne pas passer par `startExport()` de la fenêtre).
10. **Messages JUCE 8** : `MessageBoxOptions::withButton (texte)` exige un code de résultat dans cette version ; préréglages VST3 via `getVST3Client()->setPreset (MemoryBlock)`.

### Limites connues (non résolues)
- **Pas d'export MP3 / AAC** (aucun encodeur libre intégré à JUCE ; LAME demanderait un programme externe).
- **Automation du Master** : pas encore de couloir d'automation pour la piste Master.
- **Écoute d'un couloir de prise en solo** : petits artefacts possibles aux bords (préexistant, mineur).
- **Enregistrement multipiste** : vérifié à l'étape 9 sur carte simulée (4 entrées simultanées) ; reste à valider sur la vraie carte son du propriétaire (beaucoup d'entrées en même temps).
- Les effets DOC ART ne sont pas encore disponibles en VST3 / AU pour d'autres logiciels (étape 10).

---

## 5. Prochaines étapes (feuille de route)

Le cahier des charges V6 (« DAW professionnelle et écosystème de plugins natifs ») est découpé en 10 étapes ; 1 à 9 sont faites.

1. **Étape 10 — Les effets DOC ART en VST3 / AU** (PHASE 3 du cahier des charges, « étudier puis faire ») :
   - nouvelle cible CMake séparée (`juce_add_plugin`, formats VST3 + AU) qui réutilise les processeurs et l'interface de `Source/Fx/` ;
   - séparer `Theme.h` de ses dépendances au moteur (il inclut `DocArtCommon.h` / Tracktion) pour que la cible plugin compile sans Tracktion ;
   - fabriquer et tester les plugins séparément (validation, chargement dans DOC ART STUDIO comme plugins externes, état sauvegardé / rechargé) ; respecter les licences (JUCE, VST3 SDK).
2. **Livrables finaux au propriétaire** (en français) : liste des fonctions ajoutées, améliorées, tests et résultats, problèmes restants, lien de la version Mac.

À chaque étape : coder → compiler → test du groupe (`DOCART_SELFTEST_GROUPS=…`) → test complet → README + `etape.env` + `release-notes.md` → commit « V6, étape N : … » → push → suivre la CI.

---

## 6. Commandes utiles

### Récupérer le code

```bash
git clone --recursive https://github.com/davmsd5-creator/doc-art-daw.git
cd doc-art-daw
git checkout studio-voix
git submodule update --init --recursive     # Tracktion Engine + JUCE
```

### Dépendances

- **Mac** : Xcode (outils en ligne de commande), CMake ≥ 3.22, Ninja (`brew install cmake ninja`).
- **Windows** : Visual Studio 2022 (C++) et CMake (la CI utilise le générateur Visual Studio, voir plus bas).
- **Linux** (développement et tests ; paquets habituels de JUCE, liste indicative) :
  ```bash
  sudo apt install build-essential cmake ninja-build ccache pkg-config \
    libasound2-dev libjack-jackd2-dev libfreetype6-dev libfontconfig1-dev libx11-dev libxcomposite-dev \
    libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libcurl4-openssl-dev \
    libwebkit2gtk-4.1-dev libgtk-3-dev xvfb ladspa-sdk
  ```

### Configurer et compiler

```bash
# Linux / Mac (comme en local pendant le développement)
export CCACHE_DIR=$HOME/.ccache
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER_LAUNCHER=ccache   # à relancer quand on ajoute un fichier source
ninja -C build-rel
# Programme : build-rel/DocArtStudio_artefacts/Release/DOC ART STUDIO   (Mac : DOC ART STUDIO.app)

# Mac universel (comme la CI)
cmake -S . -B build -G Ninja "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" && cmake --build build --target DocArtStudio --parallel

# Windows (comme la CI)
cmake -S . -B build -A x64 && cmake --build build --config Release --target DocArtStudio --parallel
```

### Lancer

```bash
"build-rel/DocArtStudio_artefacts/Release/DOC ART STUDIO"
```

### Tests automatiques

```bash
# Test complet (5 à 9 minutes) ; sous Linux sans écran : xvfb-run
cd /tmp && xvfb-run -a -s "-screen 0 1600x1000x24" "<chemin>/DOC ART STUDIO" --selftest /tmp/st1
tail -1 /tmp/st1/report.txt          # doit afficher : SELFTEST OK
grep ECHEC /tmp/st1/report.txt       # les vérifications ratées

# Seulement certains groupes (les étapes de base tournent toujours) :
DOCART_SELFTEST_GROUPS=ExportPro,Projet xvfb-run -a ... --selftest /tmp/st2
# Groupes : Export, Fx, Automation, EditPro, Plugins, Projet, ExportPro, ... (voir SelfTest.cpp, wantGroup)

# Pendant le test : /tmp/st1/report-en-cours.txt se remplit au fur et à mesure.
# Les captures d'écran (capture-*.png) sont écrites dans le dossier du test.
```

### Suivre la CI et les versions (GitHub CLI)

```bash
gh api "repos/davmsd5-creator/doc-art-daw/actions/runs?branch=studio-voix&per_page=3" \
  --jq '.workflow_runs[] | "\(.id) \(.head_sha[0:7]) \(.status) \(.conclusion)"'
gh api repos/davmsd5-creator/doc-art-daw/actions/runs/<id>/jobs --jq '.jobs[] | "\(.name) | \(.status) \(.conclusion)"'
gh api repos/davmsd5-creator/doc-art-daw/actions/jobs/<job_id>/logs | tail -100
gh api repos/davmsd5-creator/doc-art-daw/releases/tags/voix-v6-etape-8 --jq '.assets[].name'
```

### Publier une étape

```bash
# 1. README.md : passer l'étape en « (terminée) » avec sa description
# 2. .github/etape.env : RELEASE_TAG=voix-v6-etape-N et RELEASE_TITLE=...
# 3. .github/release-notes.md : notes en français pour le propriétaire
git add Source CMakeLists.txt README.md .github/etape.env .github/release-notes.md   # jamais libs/tracktion_engine
git commit -m "V6, étape N : ..."
git push origin studio-voix
```
