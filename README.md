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
5. **Éditer** *(en test)* : scinder (Alt+X, Alt+clic), déplacer et copier (aussi vers une autre piste), rallonger ou raccourcir par les bords, fondus (durée et forme), volume des clips et normaliser, copier / couper / coller / dupliquer, cadre de sélection, calage sur la grille (J), sections (intro, couplet, refrain...) sous la règle. Tout respecte les couloirs de prises.
6. **La console** : voies d'entrée et de sortie, groupes, effets, envois, routage complet, plugins VST3/AU.
7. **Exporter** : le mix et les pistes voix en WAV.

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
