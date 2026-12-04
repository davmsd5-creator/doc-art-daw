# DOC ART STUDIO - le studio voix

Un logiciel de studio pensé pour la voix, inspiré de Cubase Pro : on importe son beat, on enregistre sa voix,
on choisit ses meilleures prises, on mixe et on exporte. Pas de MIDI ni d'instruments : tout est fait pour le chant.

Pour Mac (Apple Silicon et Intel) et Windows. Logiciel libre (GPL v3), moteur audio Tracktion Engine + JUCE.

## Télécharger

La page de l'étape en cours : **Releases** (à droite sur GitHub), puis `DOC-ART-STUDIO-Mac.zip` ou `DOC-ART-STUDIO-Windows.zip`.

## Le plan

**V1 - Enregistrer**, en 6 étapes validées une par une :

1. **La base** *(validée)* : session voix toute prête (Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix), tempo, tonalité, carte son, import du beat.
2. **Enregistrer** *(validée)* : armer une piste, s'entendre au casque, décompte, métronome.
3. **Les prises** *(en test)* : une prise par passage en boucle, et on garde les meilleurs morceaux.
4. **Éditer** : couper, déplacer, fondus, volume des clips, sections (couplet, refrain).
5. **La console** : plugins VST3/AU, envois Reverb et Delay, Bus Voix.
6. **Exporter** : le mix et les pistes voix en WAV.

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
