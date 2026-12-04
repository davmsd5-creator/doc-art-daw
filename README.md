# DOC ART STUDIO

Le DAW de **DOC ART** : enregistrer, arranger et mixer ta musique sur Mac et Windows.
Inspiré des grands studios (comme Cubase), avec son propre style : noir et or.

![Aperçu](Resources/icon.png)

## Télécharger

Va sur la page **[Releases](../../releases/latest)** et prends le fichier de ton ordinateur :

| Ordinateur | Fichier |
|---|---|
| Mac avec puce Apple (M1, M2, M3, M4...) | `DOC-ART-STUDIO-Mac.zip` |
| Windows 10 / 11 (64 bits) | `DOC-ART-STUDIO-Windows.zip` |

La première ouverture sur Mac : ouvre l'app une fois, puis **Réglages Système > Confidentialité et sécurité > Ouvrir quand même**.

## Ce que fait la version 0.1 (V1, étape 1)

- **Projets** : nouveau, ouvrir, enregistrer, enregistrer sous, projets récents. Chaque projet a son dossier dans `Documents/DOC ART STUDIO/Projets`, avec un sous-dossier `Audio` pour les sons.
- **Import audio** : WAV, AIFF, MP3, M4A, FLAC, OGG. Glisse tes fichiers depuis le Finder dans la fenêtre projet. Les MP3, M4A et FLAC sont convertis en WAV 24 bits, comme dans Cubase.
- **Enregistrement** : choisis l'entrée de la piste, arme-la (bouton rond), écoute ton micro (casque), décompte d'une ou deux mesures. Les prises vont dans le dossier `Audio` du projet, et le projet est sauvegardé tout seul après chaque prise.
- **Fenêtre projet** : déplacer les clips (aussi d'une piste à l'autre), les copier avec Option, les raccourcir par les bords, fondus d'entrée et de sortie (poignées en haut des clips), couper, dupliquer, grille magnétique, zoom, sélection au lasso.
- **Transport** : lecture, stop, enregistrement, boucle (glisse dans le haut de la règle), métronome, tempo, mesure.
- **Console de mixage** : volume, panoramique, Muet, Solo, vumètres, sortie Master.
- **Effets** : tes plugins **VST3** (et **AU** sur Mac) en insert, plus 8 effets intégrés (égaliseur, compresseur, réverbération, delay, chorus, phaser, filtre, changement de hauteur). La recherche des plugins se fait dans un processus à part : un plugin qui plante ne fait pas planter le DAW.
- **Export** : WAV 16, 24 ou 32 bits, AIFF, FLAC, en 44,1, 48 ou 96 kHz, avec normalisation à -1 dB ou à -14 LUFS pour le streaming.
- **Annuler / rétablir** sur toutes les actions.

## Raccourcis clavier

Sur Windows, remplace **Cmd** par **Ctrl**.

| Action | Raccourci |
|---|---|
| Lecture / Stop | Barre d'espace |
| Enregistrer | R (ou * du pavé numérique) |
| Revenir au début | Début, virgule ou . du pavé numérique |
| Boucle | L (ou / du pavé numérique) |
| Boucler sur la sélection | P |
| Métronome | C |
| Grille magnétique | J |
| Couper à la tête de lecture | X |
| Dupliquer | Cmd + D |
| Supprimer | Suppr / Retour arrière |
| Annuler / Rétablir | Cmd + Z / Cmd + Maj + Z |
| Ajouter une piste audio | Cmd + T |
| Importer de l'audio | Cmd + I |
| Exporter le mixage | Cmd + E |
| Console de mixage | F3 |
| Zoom avant / arrière | H / G |
| Voir tout le projet | Maj + F |
| Enregistrer le projet | Cmd + S |

Souris : Cmd + molette = zoom, Option + molette = hauteur des pistes, Maj + molette = défilement horizontal.

## Feuille de route

- **V1** : studio de base (en cours : étape 1 livrée)
- **V2** : MIDI et instruments virtuels, éditeur de notes (piano roll), éditeur de batterie
- **V3** : mixage pro : envois, pistes FX, groupes, automation, sidechain, nos propres effets
- **V4** : édition audio avancée : time-stretch, détection du tempo, comping des prises, audio vers MIDI
- **V5** : outils intelligents : séparation de stems, piste d'accords, correction de justesse

## Comment c'est fabriqué

- Langage C++ 20, moteur audio [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) (sous-module `libs/tracktion_engine`) et [JUCE](https://juce.com).
- À chaque envoi de code sur GitHub, le fichier `.github/workflows/build.yml` fabrique l'app pour Mac et Windows, lance un **test automatique** (création de projet, import, effets, coupe, export, rechargement), puis publie les fichiers sur la page Releases.
- Pour tester sur ton ordinateur : `"DOC ART STUDIO" --selftest <dossier>` écrit un rapport et une capture d'écran.

## Licence

Logiciel libre sous licence **GPL v3** (voir `LICENSE`). Tracktion Engine est sous GPL v3, JUCE sous AGPL v3, la police Inter sous SIL Open Font License (`Resources/fonts/OFL.txt`).
