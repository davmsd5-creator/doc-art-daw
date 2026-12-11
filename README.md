# DOC ART STUDIO - le studio voix

Un logiciel de studio pensé pour la voix, inspiré de Cubase Pro : on importe son beat, on enregistre sa voix,
on choisit ses meilleures prises, on mixe et on exporte. Pas de MIDI ni d'instruments : tout est fait pour le chant.

Pour Mac (Apple Silicon et Intel) et Windows. Logiciel libre (GPL v3), moteur audio Tracktion Engine + JUCE.

## Télécharger

La page de l'étape en cours : **Releases** (à droite sur GitHub), puis `DOC-ART-STUDIO-Mac.zip` ou `DOC-ART-STUDIO-Windows.zip`.

## Le plan

**V1 - Enregistrer**, en 7 étapes validées une par une :

1. **La base** *(validée)* : session voix toute prête (Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix), tempo, tonalité, carte son, import du beat.
2. **Enregistrer** *(validée)* : armer une piste, s'entendre au casque, décompte, métronome.
3. **Les prises** *(validée)* : boucle façon Cubase corrigée dans le moteur audio ; couloirs de prises façon Cubase (chaque prise dans son couloir, choix des passages à la main, écouter une prise seule, masquer, supprimer, copier ou déplacer vers une nouvelle piste).
4. **Les pistes** *(terminée)* : « Ajouter une piste » sans limite (audio mono ou stéréo, groupe, effet, dossier) avec nom, couleur, nombre, entrée et sortie ; supprimer, dupliquer, renommer, réorganiser (glisser-déposer, dossiers) ; envoyer une piste vers un groupe, et vers une piste d'effet par un envoi. Couper un groupe marche comme dans Cubase.
5. **Éditer** *(terminée)* : scinder (Alt+X, Alt+clic), déplacer et copier (aussi vers une autre piste), rallonger ou raccourcir par les bords, fondus (durée et forme), volume des clips et normaliser, copier / couper / coller / dupliquer, cadre de sélection, calage sur la grille (J), sections (intro, couplet, refrain...) sous la règle. Tout respecte les couloirs de prises.
6. **La console** *(terminée)* : console (F3) façon MixConsole avec une tranche par entrée de la carte son, par piste, groupe et piste d'effet, et le Master ; 8 effets en insert par tranche (intégrés, VST3, AU) à ajouter, ouvrir, contourner, réordonner, remplacer, supprimer ; envois vers les pistes d'effet (niveau, pré / post-fader) ; entrée et sortie de chaque piste ; fader, panoramique, M / S / R, vumètres ; recherche des plugins à part (un plugin qui plante ne fait pas planter le studio). Annuler un réglage change vraiment le son (corrigé dans le moteur audio).
7. **Exporter** *(en test)* : fenêtre « Exporter » (Cmd+E) : le mix (comme on l'entend) et les pistes séparées (avec leurs effets ou sèches, même celles qui vont dans un groupe ou qui sont coupées), sur tout le morceau, la boucle ou une section ; WAV 16, 24 ou 32 bits flottant, 44,1 ou 48 kHz ; mix normalisé à -1 dB ; jamais d'écrasement (« Lead 2.wav »...). La session ouverte n'est jamais modifiée.

Ensuite : **V2 - Polir** (chaîne voix en un plugin, correction de justesse en direct), **V3 - Accorder** (éditeur de notes
façon VariAudio), **V4 - Aligner et nettoyer**, **V5 - Outils intelligents**.

## Fabriquer soi-même

```
git clone --recursive https://github.com/davmsd5-creator/doc-art-daw.git
cd doc-art-daw
git checkout studio-voix
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target DocArtStudio --parallel
```

GitHub le fait tout seul à chaque envoi de code (onglet **Actions**).
