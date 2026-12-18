# DOC ART STUDIO — Cahier des charges complet

**Version fusionnée du 17 décembre 2026**

Ce document rassemble en un seul texte :

- le cahier des charges général de DOC ART STUDIO ;
- toutes les pages ajoutées et validées par Doc le 17 décembre 2026 ;
- les idées et retours de test de Doc ;
- l'état réel et honnête du logiciel au 17 décembre 2026 ;
- le plan de réalisation en phases.

En cas de contradiction entre un ancien texte et une décision plus récente de Doc, **la décision la plus récente de Doc gagne**. Les corrections de noms du 17 décembre 2026 sont donc déjà appliquées dans ce document.

---

## Sommaire

1. Vision du projet
2. Règles absolues
3. État actuel honnête du logiciel
4. Plateformes et technique
5. Langues
6. Direction artistique, thèmes et couleurs
7. Interface complète
8. Projets et sessions
9. Enregistrement
10. Prises, voies de prises et montage des meilleures parties
11. Édition audio
12. Justesse de la voix et alignement
13. Console de mixage
14. Automation
15. Groupes, bus et routage
16. Presets, collections et chaînes vocales
17. Les plugins : règles communes
18. Famille Voix
19. Famille Égaliseurs
20. Famille Dynamique
21. Famille Multibande
22. Famille Espace : reverbs, delays, stéréo
23. Famille Couleur : saturations et tranches de console
24. Famille Mesure et aide
25. Assistants et voix de référence
26. Mic Mod : changer le caractère du micro
27. Mastering
28. Export
29. Sauvegarde, récupération et compatibilité
30. Performance et stabilité
31. Plugins indépendants VST3 et AU
32. Phases de réalisation
33. Critères de validation
34. Contradictions et points à trancher
35. Directive finale

---

## 1. Vision du projet

### 1.1 Ce qu'est DOC ART STUDIO

DOC ART STUDIO est le logiciel de production audio de Doc.

C'est une station de travail audio professionnelle, spécialisée dans la voix :

- enregistrer la voix ;
- nettoyer la voix ;
- corriger la justesse ;
- aligner les doubles et les chœurs ;
- mixer la voix avec l'instrumental ;
- appliquer reverb, delay et effets ;
- masteriser ;
- exporter le titre fini.

Le traitement vocal doit être **très poussé et très avancé**, du nettoyage au mastering.

### 1.2 Ce que le logiciel doit réunir

- Un enregistrement multipiste fiable.
- Des outils professionnels d'édition audio.
- Une console de mixage complète.
- Des plugins natifs de haut niveau, nommés par Doc.
- Des outils spécialisés pour la voix.
- Des presets, des collections personnelles et des chaînes vocales complètes.
- Des outils de mesure et d'analyse réels.
- Un système de références audio.
- Des assistants qui écoutent et proposent, sans jamais imposer.
- Un export professionnel.
- La possibilité d'utiliser les plugins DOC ART dans d'autres logiciels, en VST3 et AU.

### 1.3 Philosophie

DOC ART STUDIO doit être un vrai logiciel de studio, pas une image qui ressemble à un logiciel.

Chaque bouton visible doit faire quelque chose de réel dans le moteur audio.

Le logiciel privilégie :

- la qualité du son ;
- la stabilité ;
- la précision ;
- la fluidité de travail ;
- la simplicité d'utilisation ;
- la liberté de configuration ;
- la compatibilité avec les environnements professionnels.

Le projet avance étape par étape, sans casser ce qui fonctionne déjà.

### 1.4 Logiciels de référence

On s'inspire du meilleur de chaque référence, sans copier leur code, leurs logos, leurs noms de marque protégés ni leurs interfaces protégées :

- **Cubase Pro** : la base du travail. Architecture, pistes, inspecteur, boîte à outils, inserts, envois, menus au clic droit, règle de temps, coupe des silences, VariAudio.
- **Fender Studio Pro 8** : la modernité et la simplicité. Interface épurée, panneaux, navigation, tranche de console intégrée, modèles de sessions.
- **Logic Pro** : le Flex Time pour ralentir le projet, le Flex Pitch, le Mastering Assistant, la grande palette de couleurs, la simplicité de dessin de l'automation.
- **Melodyne** : la précision de l'éditeur de justesse, le naturel, le vibrato, le formant, l'écoute en direct.
- **RePitch** : la rapidité de l'édition de justesse. Doc le juge le meilleur sur ce point.
- **Vocalign** : l'alignement des doubles et des chœurs, en rythme et en hauteur.
- **Antares Auto-Tune** : la correction en temps réel pendant l'enregistrement, le suivi de la voix note par note.
- **Nectar (iZotope)** : l'assistant qui écoute la voix et propose la chaîne.
- **StudioVerse (Waves)** : les chaînes toutes prêtes par style et par rôle.
- **VocalChain (Cubase)** : la simplicité et la légèreté d'une chaîne vocale en un plugin.
- **Pro-Q / Pro-C (FabFilter)** : les écrans visuels en temps réel.
- **SuperVision (Steinberg)** : les modules de mesure combinables.
- **FL Studio** : les thèmes de couleur du logiciel et des plugins.
- **iZotope RX** : le nettoyage fin de la bouche, les plosives, les clics.
- **Waves Vocal Rider** : le niveleur vocal automatique.
- Les grandes références de plugins citées famille par famille dans ce document.

Les références visuelles fournies par Doc sont rangées dans le dossier `references-visuelles/` : compresseur bus type SSL, compresseur moderne type Pro-C 3, FET type CLA-76, optique type LA-2A / CLA-2A, Mic Mod, EQ type Pro-Q 4, console et projet type Cubase, EQ graphique 31 bandes.

Règle d'inspiration : même disposition, mêmes contrôles, même façon de travailler que les références, mais identité propre DOC ART STUDIO. Aucun logo, aucun code source, aucun élément protégé copié.

---

## 2. Règles absolues

Ces règles ne se négocient pas.

### 2.1 La voix d'abord

- Le logiciel se concentre sur le traitement audio et la voix.
- **Pas de MIDI, pas de partition pour le moment.**
- Pas d'instruments virtuels, pas de synthétiseurs, pas de séquenceur d'instruments.
- Pas de fonctions DJ : DOC ART STUDIO n'est pas DOC DJ STUDIO.
- Pas de séparation automatique des stems dans le logiciel, pour ne pas alourdir le moteur. En revanche, traiter un fichier déjà séparé ou importé par Doc est normal et prévu, par exemple une voix isolée pour l'option « Étudier cette voix ».

### 2.2 Tout doit être réel

- **Aucun bouton fictif ou décoratif.**
- Aucune simulation de traitement.
- **Aucune mesure inventée** : niveaux, LUFS, True Peak, spectre, latence et processeur doivent être mesurés sur le signal réel.
- Aucune forme d'onde fictive : les formes d'onde viennent des vrais fichiers audio et se mettent à jour après édition.
- Aucun traitement complexe remplacé par un simple changement de volume présenté comme une vraie compression, égalisation ou correction.
- Aucune compatibilité annoncée sans test réel, en particulier pour VST3 et AU.
- Aucune fonction déclarée terminée sans validation.

### 2.3 Doc décide

- **Aucune modification automatique sans validation de Doc.**
- Les assistants proposent ; Doc valide avant application.
- Chaque réglage proposé reste modifiable bouton par bouton. Pas de boîte noire.
- Une tonalité détectée est une proposition, jamais imposée.
- Un preset ou une chaîne ne remplace jamais les réglages de Doc sans validation.
- Avant une suppression importante, le logiciel donne le compte exact et demande confirmation. L'annulation doit être possible.

### 2.4 Ne rien casser

- **Compatibilité des anciennes sessions** : les anciens projets `.docart` doivent rester ouvrables.
- Aucune perte silencieuse : si un ancien effet disparaît du parcours, les sessions qui l'utilisent restent ouvrables par conversion ou lecture compatible.
- Les presets personnels de Doc ne sont jamais écrasés silencieusement.
- Aucune régression : une nouvelle fonction ne doit pas casser les fonctions existantes.
- Ne pas reconstruire une fonction déjà opérationnelle sans raison technique claire.
- Ne pas réécrire toute l'architecture sans raison.

### 2.5 Projet neuf totalement vide

Quand Doc crée un nouveau projet, il est **complètement vide** :

- aucune piste créée automatiquement ;
- pas de Beat, Lead, Double, Backs, Chœurs, Ad-libs précréés ;
- pas de bus vocal, groupe, routage, insert ou envoi précréés ;
- la liste des pistes est vide ;
- la console est vide de canaux précréés.

Doc crée lui-même ses pistes, les nomme, les colore, les organise et choisit leur type.

Des modèles de session peuvent être proposés, uniquement à la demande de Doc : session vide, production vocale, lead et chœurs, enregistrement multipiste, modèle personnel. Aucun modèle n'est chargé automatiquement, et tout modèle reste modifiable.

### 2.6 Propriété intellectuelle

Interdit de copier :

- le code source des autres logiciels ;
- leurs ressources propriétaires ;
- leurs logos ;
- leurs éléments graphiques protégés ;
- leurs interfaces de manière servile ;
- leurs algorithmes propriétaires.

DOC ART STUDIO possède son propre code, son propre moteur, ses propres interfaces, sa propre identité visuelle, ses propres algorithmes et ses propres presets.

Les noms de plugins choisis par Doc le 17 décembre 2026 sont repris tels quels dans ce document, y compris les noms de types connus que Doc a décidé de garder. Le travail de code ne doit copier ni marque, ni interface protégée, ni code.

### 2.7 Langage simple

Doc ne code pas. Les comptes rendus se font en français simple, une étape à la fois, avec des preuves : ce qui est codé, compilé, testé, et ce qui ne l'est pas encore.

---

## 3. État actuel honnête du logiciel

État au 17 décembre 2026. Il faut partir de là, sans refaire ce qui existe.

### 3.1 Base publiée

- Dépôt GitHub : `doc-art-daw`, compte `davmsd5-creator`.
- Branche de travail : **`studio-voix`**. La branche `main` est quasi vide et n'est pas la base de travail.
- Le travail de Claude s'est arrêté le 13 décembre 2026 à la **V6 étape 8, export pro**.
- **Release `voix-v6-etape-8` publiée** le 13 décembre 2026, fichiers Mac et Windows, rapports de fabrication terminés par `SELFTEST OK`.
- Environ 48 000 lignes de code, 121 fichiers, 43 commits à ce stade.
- **554 tests automatiques réussis sur 554** à l'étape 8.
- Point faible connu : la version Mac universelle a été fabriquée et testée sur Intel ; le rapport de test automatique Apple Silicon manquait en fabrication automatique. À vérifier dans la prochaine release.

### 3.2 Terminé en local, pas encore publié

- **Étape 9, moteur** : terminée et testée localement le 17 décembre 2026. Indicateur processeur et décrochages, latence affichée, lissage sans clic des paramètres continus, audit du fil audio, correctif d'un plantage réel lié aux minuteurs après fermeture, fabrication Apple Silicon, documentation de dépendance. **574 tests sur 574.** Commit local `42be33f`, patch de secours `etape-9-moteur.patch`. **Non publiée** : la publication GitHub est bloquée par un refus d'écriture 403.
- **Phase Bibliothèque** : terminée localement le 17 décembre 2026. Moteur central de presets, collections personnelles, chaînes vocales complètes avec 7 chaînes d'usine dont Afrobeat Lead Chain et Clean Speech, presets par rôle pour Compresseur et Voix, compatibilité des anciens réglages et sessions. **596 tests sur 596.** Commit local `058ce1e`, patch `presets-collections-chaines.patch`. **Non publiée**, aucun envoi GitHub tenté pour cette phase.
- La fenêtre Bibliothèque a été vérifiée par capture automatique, pas encore manipulée par Doc.

Ne pas refaire l'étape 9 ni la Bibliothèque. La prochaine phase logique est la **Dynamique**, sauf si Doc choisit d'abord la correction légère de l'écoute en direct de l'éditeur de justesse.

### 3.3 Déjà présent dans le code, d'après l'audit du 17 décembre 2026

- Pistes illimitées : audio, groupe, effet, dossier.
- Voies de prises et montage des meilleures parties.
- Édition complète.
- Console : 8 inserts, envois pré et post-fader, AUX, plugins VST3/AU externes chargés dans le logiciel.
- Automation.
- Effets natifs existants : EQ 8 bandes, compresseur, gate, de-esser, transitoires, limiteur True Peak, saturation, reverb, delay synchronisé au tempo, chaîne voix, justesse, nettoyage du bruit, master.
- Correction de justesse graphique et en direct.
- Assistant mix et master avec validation.
- Mastering LUFS / True Peak et export pro : groupes et retours d'effet, WAV / AIFF / FLAC jusqu'à 96 kHz, rapport d'export.
- Sauvegarde automatique et récupération.

### 3.4 À améliorer, d'après l'audit

- Presets à organiser par rôle vocal et par familles demandées.
- Un seul compresseur, sans caractères distincts FET, optique, vintage, bus.
- Un seul EQ, sans caractères analogiques Pultec, air band, etc.
- Pas de Tap Tempo ni de synchronisation tempo de la reverb.
- Familles delay incomplètes : freeze, reverse, pitch, multi-tap à étudier.
- Justesse sans modes Simple / Avancé / Live formalisés, sans Humanize, Flex Tune, formant complets.
- Assistant limité au mix et au master.
- Pas de couloir d'automation pour Master, envois et bus.
- Sidechain externe absent : seul un coupe-bas du détecteur existe.

### 3.5 Absent, d'après l'audit

- Compression multibande.
- Suppression dynamique des résonances.
- Moteur central de presets au moment de l'audit ; depuis, la phase Bibliothèque l'a réalisé en local.
- Étape 10 : effets DOC ART en vrais plugins VST3/AU pour Cubase, Logic et autres logiciels.

### 3.6 À vérifier sur le vrai matériel de Doc

- Enregistrement multipiste simultané sur sa vraie carte son.
- Bouton E de tranche.
- Sorties casque dédiées.
- Étape 9 en multipiste sur sa vraie carte son.
- Rapport Apple Silicon dans la prochaine release.
- Éditeur de justesse sur sa vraie voix après correction de l'écoute en direct.

### 3.7 Retours de test de Doc à corriger

1. **Éditeur de justesse sans écoute en direct** : déplacer une note ne produit aucun son ; il faut appliquer pour entendre. Correction prioritaire.
2. **Interface jugée trop « IA » et amateur** : refonte visuelle professionnelle exigée.
3. **Égaliseur générique « 4-Band Equaliser » en anglais** : à retirer du parcours utilisateur.
4. **Hauteur des pistes introuvable** : impossible de trouver comment élargir une piste en hauteur.
5. **Prises en boucle** : des pistes se créent toutes seules après quelques prises, et déplacer une prise déplace l'autre. Comportement à corriger.

---

## 4. Plateformes et technique

### 4.1 Systèmes

- macOS.
- Windows.

Les différences entre les deux systèmes sont prises en compte dès la conception.

### 4.2 Technologies existantes à conserver

- C++20.
- JUCE 8.
- Tracktion Engine.
- CMake.
- Ninja.
- VST3.
- Audio Units, AU, sur macOS.

Auditer les choix existants avant toute modification importante. Conserver l'architecture existante autant que possible.

Règles du projet déjà établies :

- tout en français dans le travail et les comptes rendus ;
- ne jamais commiter `libs/tracktion_engine` ;
- lambdas de menu macOS sans capture de piste ou d'Edit ;
- suffixe `_fr` pour tout texte accentué dans le code ;
- après un envoi touchant `build.yml`, attendre la fin de fabrication avant tout autre envoi ;
- Doc ne compile pas lui-même : il télécharge les versions des Releases GitHub ;
- quand Doc demande du code, fichiers complets, jamais des morceaux à remplacer.

### 4.3 Architecture modulaire

Séparer clairement :

- moteur audio ;
- enregistrement ;
- édition audio ;
- arrangement ;
- console de mixage ;
- routage ;
- automation ;
- effets natifs ;
- système de plugins ;
- presets et collections ;
- chaînes vocales ;
- analyse audio ;
- références audio ;
- export ;
- gestion des projets ;
- interface graphique ;
- langues et traduction ;
- thèmes et couleurs.

Les modules communiquent par des interfaces clairement définies, sans dépendances inutiles.

### 4.4 Format de projet

Format natif : **`.docart`**.

Il conserve :

- structure de la session ;
- pistes et fichiers audio associés ;
- positions et éditions ;
- automations ;
- paramètres des plugins ;
- chaînes d'effets ;
- routages ;
- marqueurs ;
- références audio ;
- configurations de mixage ;
- couleurs des pistes et des morceaux ;
- hauteurs des pistes ;
- unité de la règle de temps ;
- bloc-notes et notes par piste ;
- positions des fenêtres épinglées ;
- espaces de travail ;
- langue et thèmes choisis, si Doc le souhaite dans la session.

Toute migration de format est contrôlée et documentée. Les anciens projets restent exploitables.

---

## 5. Langues

- **Français par défaut.** C'est le projet de Doc.
- Choix de langue dans les réglages, pour un ami anglophone ou autre.
- Langues visées, dans l'ordre : **français, anglais, puis langues internationales, avec lingala et swahili souhaités par Doc**.
- Le swahili est très parlé en Afrique de l'Est, le lingala aussi. Les traductions peuvent être préparées avec l'aide de l'IA, puis relues par Doc ou par une personne qui parle vraiment la langue, pour que les mots du studio sonnent juste.
- Traduire : menus, aide, noms d'effets traduisibles, messages, bloc-notes d'aide.
- Le changement de langue ne modifie ni les sessions, ni les presets, ni les chaînes.
- Prévoir l'architecture de traduction dès le départ. Chaque langue ajoutée doit être complète et relue : aucun texte manquant, aucun bouton fictif.
- Les noms de plugins décidés par Doc restent tels quels, sauf décision contraire de Doc. La famille Mesure et aide porte des noms en anglais : Analyzer, Reference, Voice Assistant, Mastering Assistant.
- Les noms de presets d'usine peuvent rester en anglais, comme Afrobeat Lead Chain, si Doc le valide. Point signalé en section 34.

---

## 6. Direction artistique, thèmes et couleurs

### 6.1 Exigence de Doc

> Beau à voir, pas comme si c'était généré par IA, mélanger les couleurs comme un vrai artiste.

- Le logiciel et les plugins doivent être beaux à voir.
- Couleurs harmonieuses, matières et typographie soignées.
- Aucun rendu générique, aucun aspect « généré par IA », aucun niveau amateur.
- Face avant type rack pour les plugins : gros boutons lisibles, valeurs faciles à lire, VU-mètre à aiguille quand il le faut, écran visuel temps réel quand il le faut.
- Noms d'effets simples, identité propre DOC ART STUDIO.
- Éviter les effets visuels excessifs, les animations inutiles, les éléments décoratifs sans fonction et les écrans surchargés.
- La base sombre anthracite et les gris neutres restent une possibilité de thème, sans néons ni dégradés décoratifs imposés. Les thèmes permettent à Doc de choisir d'autres ambiances.

Doc a aimé la couleur de l'image du compresseur bus SSL générée le 17 décembre 2026 : ce niveau de finition est la référence à atteindre dans le vrai logiciel.

### 6.2 Thèmes du logiciel

Comme FL Studio :

- thèmes de couleur pour tout le logiciel : sombre, claire, colorée, et thèmes personnels ;
- changement d'ambiance complète en un clic ;
- thèmes sauvegardés dans les réglages et les espaces de travail ;
- un bouton thème dans la barre du haut, avec palette en un clic ;
- raccourcis personnels possibles avec touche spéciale, par exemple Ctrl + chiffre, pour ne pas gêner les raccourcis normaux. Les lettres seules sont déjà prises par les commandes du logiciel.

### 6.3 Couleurs des plugins

- Chaque plugin peut changer de couleur dans ses paramètres.
- **10 couleurs par plugin, numérotées 1, 2, 3, 4, 5, 6, 7, 8, 9, 0.**
- Le choix est gardé en mémoire pour chaque plugin.
- Un plugin peut suivre le thème global du logiciel ou garder sa propre couleur.
- Cela vaut pour tous les plugins : SSL, Comp Pro, EQ Pro D 4, Doc C4, Doc C6, MB Pro, et tous les autres.

### 6.4 Couleurs des pistes et des morceaux

Palette plus large que celle de Cubase, dans l'esprit de Logic Pro et Fender Studio Pro :

- colorer **toute une piste** d'un coup ;
- colorer **un seul morceau coupé** sur une piste, indépendamment du reste, par exemple pour marquer la meilleure phrase, un refrain ou un passage à refaire ;
- couleurs par rôle vocal proposées automatiquement : lead, double, backs, chœurs, ad-libs, reverb, delay ;
- palette personnalisable, couleurs personnelles enregistrées ;
- couleurs sauvegardées dans la session et retrouvées à la réouverture ;
- accès rapide par clic droit et par la barre d'outils.

---

## 7. Interface complète

### 7.1 Organisation générale

Zones à prévoir, affichables, masquables, redimensionnables et organisables par Doc :

1. Barre de menus.
2. Barre d'outils et transport.
3. Règle de temps.
4. Zone centrale d'arrangement avec les pistes.
5. Inspecteur de piste à gauche.
6. Console de mixage.
7. Browser / Média.
8. Fenêtres des plugins, épinglables.
9. Analyseurs.
10. Références audio.
11. Bloc-notes de projet.
12. Panneaux de navigation et d'édition.

### 7.2 Barre de menus

Menus : **Fichier, Édition, Projet, Audio, Média, Transport, Studio, Espaces de travail, Fenêtre, Aide.**

Pas de menu MIDI, pas de menu Partition, pas de VST Cloud. Chaque menu ne contient que des actions réelles, en français par défaut, avec raccourcis indiqués.

Contenu attendu :

- **Audio** : traitement, coupe automatique des silences, nettoyage, rendu de piste, gel de piste, normalisation, détection de tempo et de tonalité.
- **Média** : bibliothèque de beats et de fichiers audio, import, prises et exports récents, recherche d'un son.
- **Espaces de travail** : dispositions d'écran enregistrées, par exemple Enregistrement, Édition, Mixage, Mastering, plus les dispositions personnelles de Doc.
- **Fenêtre** : ouvrir et fermer console, inspecteur, éditeur de justesse, bibliothèque de presets et chaînes, analyseur, bloc-notes.
- **Fichier, Édition, Projet, Transport, Studio, Aide** : actions réelles correspondantes, sans menu vide ni action fictive.

La barre actuelle Fichier, Édition, Transport, Projet, Affichage, Studio, Aide doit être complétée dans ce sens.

### 7.3 Barre d'outils

Barre complète et personnalisable. Doc choisit les boutons qu'il utilise vraiment ; les autres se cachent. Icônes claires, raccourcis affichés au survol.

- **Outils d'édition** : flèche, sélection de zone, ciseaux, colle, gomme, loupe, mute de clip, crayon, écoute, Time Warp.
- **Transport** : retour au début, lecture, pause, stop, enregistrement, boucle, métronome, décompte.
- **Affichage** : inspecteur, console, éditeur de justesse, bibliothèque, bloc-notes.
- **Grille et magnétisme** : activer, régler la finesse.
- **Couleurs** : palette rapide pour la piste ou le morceau sélectionné.
- **Thème** : bouton de thème du logiciel.

### 7.4 Transport

- Lecture, pause, stop, enregistrement.
- Retour au début et navigation temporelle.
- Position de lecture, tempo de session, mesure temporelle.
- Marqueurs et sections.
- Bouclage d'une sélection.
- Points de lecture et d'enregistrement.
- Métronome et décompte.
- Tempo central et Tap Tempo, utilisés par reverb, delay et détection.

Toutes les commandes agissent réellement sur le moteur audio.

### 7.5 Règle de temps et unités

Règle au-dessus des pistes, dans la clarté de Cubase :

- choix d'unité d'affichage : **mesures et temps, secondes, échantillons, timecode** ;
- boucle déplaçable et redimensionnable directement sur la règle ;
- grille et magnétisme réglables ;
- marqueurs et sections ;
- unité mémorisée dans la session.

### 7.6 Hauteur des pistes

Correction du retour de test de Doc :

- glisser le bord bas de l'en-tête de piste pour régler sa hauteur ;
- hauteurs prédéfinies : petite, moyenne, grande ;
- zoom vertical global pour toutes les pistes ;
- zoom horizontal et vertical de l'arrangement ;
- hauteur mémorisée par piste et sauvegardée dans la session.

### 7.7 Inspecteur de piste

Panneau à gauche, dans l'esprit de Cubase et Fender Studio Pro, affichable et masquable, en français par défaut.

Pour la piste sélectionnée :

- nom, couleur, rôle ;
- mute, solo, armement d'enregistrement, écoute ;
- automation lecture et écriture ;
- volume, panoramique, délai de piste ;
- préréglages de piste ;
- routage entrée et sortie ;
- versions de piste ;
- inserts et envois accessibles sans ouvrir la console ;
- EQ intégré accessible directement.

But : régler la piste sans ouvrir la console à chaque fois.

### 7.8 Console de mixage : disposition

Disposition validée par Doc : **inserts à gauche, envois à droite, égaliseur intégré au centre** de la tranche.

- Clarté de Cubase, modernité de Fender Studio Pro.
- EQ et dynamique accessibles directement dans la console et dans l'inspecteur, sans ouvrir dix fenêtres.
- Détail complet de la console en section 13.

### 7.9 Menus au clic droit

Menus contextuels complets, en français par défaut, rangés simplement, dans la complétude de Cubase. Sur pistes, morceaux, envois, inserts et paramètres.

Sur une piste ou des pistes sélectionnées, notamment :

- créer une piste ;
- créer un groupe ;
- créer un groupe d'effets ;
- **créer un groupe pour les pistes sélectionnées** ;
- dupliquer la piste ;
- supprimer la piste ;
- **supprimer les pistes inutilisées**, avec compte exact, confirmation et annulation ;
- masquer ou afficher la piste ;
- désactiver la piste ;
- geler la piste ;
- rendre sur place avec les effets ;
- couleur de la piste et couleur du morceau ;
- préréglages de piste ;
- automation : afficher la piste d'automation, activer, désactiver, supprimer ;
- exporter la piste ;
- **« Étudier cette voix »** pour une voix de référence placée sur une piste.

Sur un envoi, notamment :

- activer ou désactiver ;
- pré-fader ou post-fader ;
- copier l'envoi ;
- afficher la piste d'automation du niveau ;
- ajouter aux contrôles rapides.

Sur un paramètre, notamment :

- afficher la piste d'automation ;
- activer ou désactiver l'automation ;
- contrôles rapides ;
- raccourci clavier indiqué.

### 7.10 Bloc-notes de projet

- Paroles sous les yeux pendant l'enregistrement.
- **Paroles défilantes pendant la lecture.**
- Idées et passages à refaire.
- Réglages importants de la session.
- Notes par piste, par exemple « lead refait », « backs à aligner ».
- Sauvegardé dans la session.

### 7.11 Fenêtres de plugins épinglées

Idée originale de Doc.

Dans les autres logiciels, ouvrir un plugin remplace ou ferme souvent le précédent. Chez nous :

- épingler une fenêtre de plugin pour la garder visible ;
- la déplacer où Doc veut ;
- **épingler plusieurs fenêtres en même temps** ;
- continuer à travailler sur le projet et sur d'autres plugins sans perdre les fenêtres épinglées ;
- désépingler facilement ;
- positions mémorisées dans la session et les espaces de travail.
- L'analyseur aussi doit pouvoir rester épinglé pendant le mixage et le mastering.

### 7.12 Browser et Média

Browser centralisé et intelligent pour retrouver :

- fichiers audio et beats ;
- plugins ;
- presets ;
- chaînes vocales ;
- références audio ;
- projets récents ;
- contenus personnels.

Prévoir recherche, catégories, filtres, favoris, organisation, accès rapide et **préécoute réelle** qui n'interrompt pas inutilement la lecture principale.

### 7.13 Espaces de travail

- Dispositions prêtes : Enregistrement, Édition, Mixage, Mastering.
- Dispositions personnelles de Doc, à son nom.
- Chaque espace garde panneaux, tailles, fenêtres épinglées et thème si Doc le souhaite.

---

## 8. Projets et sessions

### 8.1 Écran d'accueil

À l'ouverture :

- nouveau projet ;
- ouvrir un projet ;
- projets récents ;
- récupération d'un projet après incident ;
- accès aux paramètres, dont langue et thèmes.

### 8.2 Création et organisation des pistes

- Doc crée ses pistes lui-même, les nomme, les colore, les organise, choisit leur type.
- Types existants : audio, groupe, effet, dossier. Pistes illimitées.
- Rôles vocaux proposés pour les couleurs, presets et chaînes : lead, double, backs, chœurs, ad-libs, reverb, delay, bus vocal.
- Aucune piste, aucun groupe, aucun bus créé automatiquement dans une session vide.
- Supprimer les pistes inutilisées depuis le clic droit, avec compte exact et confirmation.

### 8.3 Sauvegarde

Voir section 29 : sauvegarde manuelle, autosave configurable, récupération, versions, fichiers manquants, intégrité des médias, fermeture sécurisée.

---

## 9. Enregistrement

### 9.1 Enregistrement multipiste

- Enregistrer sur plusieurs pistes.
- Choisir les entrées audio.
- Armer chaque piste individuellement.
- Monitoring logiciel et, lorsque disponible, monitoring matériel.
- Régler les niveaux d'entrée.
- Lire pendant l'enregistrement.
- Enregistrer des prises successives.
- Gérer les fichiers enregistrés.
- Éviter toute boucle de monitoring involontaire.
- Indiquer clairement l'état de monitoring.

### 9.2 Boucle et prises

Comportement voulu par Doc, correction du retour de test :

1. Doc met une boucle et enregistre plusieurs prises.
2. Les prises restent **dans les voies de prises de la piste principale**.
3. **Aucune piste n'est créée automatiquement.**
4. C'est Doc qui décide de descendre une prise, une par une.
5. Une prise descendue devient une **nouvelle piste indépendante** : elle ne dépend plus de la piste principale et se déplace seule. Déplacer une prise ne doit jamais déplacer l'autre.

### 9.3 Performance et latence

- Différentes tailles de buffer.
- Fréquences d'échantillonnage compatibles avec le matériel.
- Gestion des périphériques audio.
- Synchronisation lecture et enregistrement.
- Stabilité pendant les longues sessions.
- **Latence réelle mesurée et affichée** lorsque c'est possible.
- Indicateur processeur et décrochages, déjà réalisé en local à l'étape 9.
- Enregistrement multipiste simultané à valider sur la vraie carte son de Doc.
- Envois casque séparés pour l'enregistrement, à vérifier et compléter.

### 9.4 Ralentir le projet pour chanter

- Ralentir ou accélérer le projet, donc l'instrumental, pour enregistrer un passage difficile à prononcer, puis revenir à la vitesse normale.
- **Hauteur conservée** pendant le ralentissement.
- Étirement temporel des clips dans l'esprit du Flex Time automatique polyphonique de Logic Pro.
- La voix enregistrée à vitesse réduite doit rester naturelle une fois le projet revenu au tempo normal, sans déformation.

### 9.5 Bloc-notes pendant la prise

Paroles visibles et défilantes pendant l'enregistrement, notes de passages à refaire. Voir 7.10.

---

## 10. Prises, voies de prises et montage des meilleures parties

Fonction essentielle pour la voix professionnelle.

### 10.1 Voies de prises

Conserver plusieurs prises d'une même partie vocale. Chaque prise peut être :

- conservée ;
- écoutée ;
- comparée ;
- sélectionnée ;
- renommée si nécessaire ;
- utilisée dans le montage final ;
- descendue par Doc vers une piste indépendante, une par une.

Les prises originales restent toujours accessibles.

### 10.2 Montage des meilleures parties

Doc choisit les meilleurs passages de plusieurs prises pour construire l'interprétation finale :

- sélection de portions ;
- découpage des prises ;
- assemblage de segments ;
- prévisualisation ;
- transitions entre segments ;
- ajustement des limites ;
- écoute comparative ;
- annulation et rétablissement.

Le résultat reste modifiable sans détruire les prises originales.

---

## 11. Édition audio

### 11.1 Fonctions de base

- Importer des fichiers audio.
- Déplacer, découper, supprimer, dupliquer, copier, coller les événements et morceaux.
- Déplacement temporel précis, au magnétisme de la grille ou librement.
- Sélection de régions et de zones.
- Fondus d'entrée, de sortie et fondus croisés, anti-clic.
- Édition non destructive lorsque possible.
- Annuler et rétablir de façon fiable.
- Zoom horizontal et vertical, défilement, navigation par marqueurs.
- Sélection temporelle, boucle, repères de session, sections.
- Formes d'onde réelles, mises à jour après modification.

### 11.2 Boîte à outils complète

Dans l'esprit de Cubase, chaque outil réellement fonctionnel, avec raccourcis clavier :

- flèche de sélection et déplacement ;
- sélection de zone ;
- ciseaux ;
- colle ;
- gomme ;
- loupe ;
- mute de clip sans suppression ;
- crayon pour volume et hauteur ;
- écoute d'un endroit au clic ;
- **Time Warp** : étirer et recaler un audio au tempo.

### 11.3 Coupe automatique des silences

Après enregistrement, comme c'est bien fait dans Cubase Pro :

1. Le logiciel détecte les vides entre les phrases.
2. Il propose les coupes avec précision, en aperçu.
3. Il ne coupe **jamais dans la voix** : marge de sécurité avant et après chaque phrase.
4. Seuil réglable.
5. Fondus automatiques anti-clic.
6. Doc valide avant application, ou annule.

### 11.4 Rendu et gel de piste

Économie de processeur :

- après nettoyage et découpage, **rendre l'audio en un seul fichier propre et continu** ;
- **figer une piste avec toute sa chaîne d'effets intégrée** : EQ, compresseur, autotune et le reste, dans une nouvelle version audio, pour libérer le processeur. L'autotune consomme beaucoup ;
- l'original et ses réglages restent récupérables : dégel et retour arrière possibles ;
- aucune destruction définitive sans confirmation.

### 11.5 Couleurs d'édition

Colorer une piste entière ou un seul morceau coupé, pour marquer la meilleure phrase, un refrain, un passage à refaire. Voir 6.4.

---

## 12. Justesse de la voix et alignement

### 12.1 Un seul outil complet de correction vocale

Un outil unique et complet de correction de justesse, pour éviter plusieurs plugins redondants.

Références à combiner :

- **Melodyne** : précision de détection des notes, rendu naturel, vibrato, formant, écoute en direct. Référence principale.
- **VariAudio** : simplicité d'usage.
- **Flex Pitch** : comparaison Logic Pro.
- **RePitch** : rapidité. Doc le juge le meilleur sur ce point.
- **Auto-Tune Pro** : mode graphique et correction temps réel.
- **MetaTune et bx_crispytuner** : références du cahier général.
- **Vocalign** : alignement des doubles et chœurs.

Inspiration fonctionnelle uniquement : aucun code, logo ou interface protégée copié.

### 12.2 Quatre modes

- **Mode Simple** : correction rapide, interface accessible.
- **Mode Avancé** : paramètres détaillés.
- **Mode Graphique** : édition visuelle des notes et de la justesse.
- **Mode Live** : correction en temps réel pendant l'enregistrement ou l'écoute, avec suivi de la voix note par note et latence maîtrisée.

### 12.3 Détection, sans intelligence artificielle pour la justesse

La détection de hauteur et de notes repose sur des méthodes classiques de traitement du signal, pas sur une analyse vocale par IA. Ne pas supprimer ces fonctions classiques sous prétexte d'exclure l'IA.

Distinguer trois opérations :

1. Détecter la fréquence fondamentale, donc la hauteur chantée.
2. Identifier les notes musicales à partir des hauteurs détectées.
3. Estimer la tonalité à partir d'un ensemble de notes et d'un passage assez représentatif.

La tonalité est une **estimation**, pas une certitude. Une voix isolée ou un passage très court peut ne pas suffire.

Le logiciel permet :

- estimation et proposition de tonalité ;
- validation manuelle par Doc ;
- modification manuelle ;
- choix de la gamme ;
- affichage des notes détectées ;
- niveau de confiance lorsque c'est pertinent.

Aucune tonalité proposée n'est imposée automatiquement.

### 12.4 Réglages

Chaque réglage a un effet réel et mesurable :

- vitesse de correction ;
- humanisation ;
- tolérance naturelle de justesse ;
- formant ;
- vibrato ;
- transitions entre notes ;
- intensité de correction ;
- correction naturelle ;
- effet autotune assumé, hard tune.

### 12.5 Éditeur graphique et écoute en direct

Exigence prioritaire, retour de test de Doc :

- **aperçu audio immédiat pendant le déplacement d'une note** ;
- lecture reflétant les corrections en cours **avant application** ;
- bouton Écouter fonctionnel sur l'état en cours d'édition ;
- comparaison facile avec la prise d'origine, avant et après.

L'éditeur permet aussi :

- affichage des notes détectées et de la justesse ;
- déplacement des notes, correction de hauteur ;
- ajustement de durée lorsque pris en charge ;
- gestion des transitions ;
- préservation des glissandos naturels ;
- modifications non destructives et modifiables ;
- annuler et rétablir ;
- enregistrement original toujours conservé.

### 12.6 Alignement des doubles et chœurs

Dans l'esprit de Vocalign :

- aligner les doubles et les chœurs sur le lead, en rythme et en hauteur ;
- proposition d'abord, validation par Doc ;
- réglage de l'intensité d'alignement, pour garder un rendu naturel ;
- comparaison avant et après.

### 12.7 Correction en temps réel

- Latence maîtrisée et **latence réelle mesurée**.
- Stabilité du moteur audio, absence de coupures provoquées par l'outil.
- Gestion correcte des buffers et des fréquences d'échantillonnage.
- La stabilité de l'enregistrement reste prioritaire.
- Suivi de la voix en direct, correction naturelle ou effet assumé.

### 12.8 Presets de justesse

Presets modifiables, jamais appliqués sans validation :

- Afrobeat Lead
- R&B Natural
- Modern Pop
- Smooth Vocal
- Choir Tuning
- Background Vocals
- Creative Ad-libs
- Hard Tune
- Transparent Correction

---

## 13. Console de mixage

### 13.1 Chaque canal

Selon son type :

- fader de volume ;
- panoramique ;
- mute, solo, armement d'enregistrement, monitoring, tous réels ;
- vu-mètre réel ;
- inserts ;
- envois ;
- entrées, sorties, routage ;
- EQ intégré ;
- délai de piste ;
- couleur et rôle.

### 13.2 Inserts

- Ajouter, supprimer, déplacer, changer l'ordre des effets.
- Activer et désactiver chaque effet, bypass propre.
- Ouvrir l'interface du plugin, l'épingler si Doc veut.
- Sauvegarder les paramètres, retrouvés à la réouverture du projet.
- 8 inserts par tranche dans le code actuel ; garder au minimum ce niveau.

### 13.3 Envois

Panneau des envois clair, dans l'esprit de Cubase :

- chaque envoi nommé : Parallel Comp, Slap Delay, Reverb courte, Reverb large, etc. ;
- niveau de chaque envoi ;
- activation et désactivation ;
- **pré-fader ou post-fader** ;
- copier un envoi ;
- piste d'automation du niveau d'envoi ;
- retours d'effet gérés et sauvegardés ;
- **envois casque séparés** pour l'enregistrement ;
- compression parallèle par envoi, déjà présente, à présenter clairement.

Les AUX parallèles existent déjà ; il manque cette présentation claire et ces options par envoi.

### 13.4 Vue du canal sélectionné

Vue regroupant l'essentiel du canal sélectionné : inserts, traitements, envois, niveau, panoramique, routage, paramètres importants, état des processeurs. Navigation rapide, sans remplacer les interfaces détaillées des plugins. C'est le rôle de l'inspecteur, section 7.7.

### 13.5 Dim Solo

Étudier et intégrer un Dim Solo : réduire le niveau des autres canaux pendant l'écoute d'un canal en solo. Comportement configurable et testé.

---

## 14. Automation

Profondeur de Cubase, simplicité de dessin de Logic, poussée plus loin, rendu soigné.

### 14.1 Fonctions

- Modes lecture et écriture, Read et Write, plus modes d'écriture supplémentaires lorsque techniquement pris en charge.
- Points d'automation et courbes.
- Déplacer, supprimer, copier, coller les points.
- Zoom et édition précise.
- Dessin simple de courbes douces.

### 14.2 Paramètres automatisables

- Volume et panoramique.
- Paramètres des plugins.
- Niveaux d'envoi.
- Paramètres de traitement et de correction vocale.
- **Master, bus et groupes** : couloir d'automation à compléter.
- Sidechain et paramètres qui le prévoient.

### 14.3 Supprimer, activer, désactiver

- Supprimer un point d'automation.
- Supprimer l'automation d'un paramètre.
- Supprimer toutes les automations d'une piste, avec confirmation et annulation.
- **Activer et désactiver l'automation par paramètre, par piste et globalement, sans perdre les courbes.** Doc désactive pour comparer, réactive et tout revient.

### 14.4 Sauvegarde

Les automations sont sauvegardées dans le projet et relues correctement à la lecture. L'étude d'une voix de référence peut proposer une automation, validée par Doc avant application.

---

## 15. Groupes, bus et routage

### 15.1 Création libre

Doc crée librement groupes, bus, bus de traitement, bus de retour et routages parallèles, dont la compression parallèle. Aucun bus n'est créé automatiquement dans une session vide.

### 15.2 Groupe direct depuis plusieurs pistes

- Sélectionner plusieurs pistes, par exemple cinq pistes de chœurs.
- Clic droit : **créer un groupe pour les pistes sélectionnées**, routage automatique d'un coup, sans envoyer les pistes une à une.
- Menu complet : créer une piste, créer un groupe, créer un groupe d'effets, créer un groupe pour les pistes sélectionnées.
- **C'est Doc qui nomme le groupe.** Nom et couleur peuvent être proposés selon le rôle, modifiables.
- Annulation possible.

### 15.3 Routage

- Connecter entrées, pistes, groupes, bus et sorties.
- Interface présentant clairement les connexions.
- Routages sauvegardés et restaurés avec le projet.
- Sidechain externe pour les processeurs qui le prévoient, à compléter : absent dans l'audit, seul un coupe-bas du détecteur existe.

---

## 16. Presets, collections et chaînes vocales

État : moteur central de presets, collections personnelles et chaînes vocales terminés en local dans la phase Bibliothèque, 596 tests sur 596, non publiés. Cette partie sert à les valider et les compléter, pas à les reconstruire.

### 16.1 Bibliothèque centrale de presets

Catégories :

- Voix
- Égaliseurs
- Dynamique
- Multibande
- Espace : reverb, delay, stéréo
- Couleur : saturation, tranches
- Justesse
- Mic Mod
- Chaînes vocales
- Mesure et aide

Gestion par Doc :

- créer, modifier, renommer, dupliquer, supprimer un preset ;
- classer, favoris, recherche ;
- importer, exporter ;
- sauvegarder ses propres collections personnelles ;
- presets par rôle vocal : lead, double, backs, chœurs, ad-libs, bus vocal ;
- presets par style et objectif, dont afrobeat ;
- gestion de versions quand le format des paramètres évolue ;
- compatibilité des anciens réglages ;
- **jamais remplacer silencieusement les presets personnels de Doc**.

Les presets conservent leurs paramètres réels. Tous les presets d'usine restent modifiables.

### 16.2 Chaînes vocales

Système complet de gestion des chaînes de traitement vocal :

- ajouter des plugins, organiser leur ordre ;
- modifier les paramètres, activer ou désactiver chaque effet, supprimer un effet ;
- sauvegarder, charger, dupliquer, renommer une chaîne ;
- exporter ou partager une chaîne lorsque le format le permet ;
- exemples éditables pour lead, chœurs, backs, ad-libs, bus vocal, uniquement comme modèles facultatifs, jamais créés automatiquement dans une session vide ;
- 7 chaînes d'usine déjà réalisées en local, dont Afrobeat Lead Chain et Clean Speech ;
- chaînes d'usine par style et par rôle, prêtes en un clic, dans l'esprit de StudioVerse ;
- Doc reste libre de l'ordre et de la composition.

Une chaîne peut regrouper EQ, compression, multibande, de-esser, saturation, reverb, delay, justesse, Mic Mod et autres processeurs disponibles.

### 16.3 Chaîne vocale en un plugin

Voir **Chaîne vocale** en 18.1 : assistant qui propose, chaînes prêtes, simplicité, validation par Doc.

---

## 17. Les plugins : règles communes

### 17.1 Objectif

Une collection de processeurs natifs professionnels, identité DOC ART cohérente, noms exacts décidés par Doc le 17 décembre 2026.

Les références citées servent à comprendre les fonctions, le comportement et l'ergonomie attendus. Aucune copie de code, de ressources ou d'interface protégée. On pousse toujours plus loin que les références.

### 17.2 Chaque plugin doit avoir

- un vrai traitement audio ;
- des paramètres fonctionnels, aucun bouton décoratif ;
- une interface adaptée, belle à voir, face avant type rack quand c'est pertinent ;
- de gros boutons lisibles et des valeurs faciles à lire ;
- des presets modifiables ;
- la sauvegarde de son état ;
- l'automation de ses paramètres ;
- un bypass propre et une comparaison à niveau compensé lorsque c'est pertinent ;
- **10 couleurs numérotées de 1 à 9 puis 0**, choisies dans ses paramètres ;
- une fenêtre épinglable ;
- des tests audio et techniques.

### 17.3 Visualisation en temps réel

- **Tous les compresseurs** : grande aiguille VU-mètre dans l'esprit du LA-2A, qui bouge avec la voix, **et** écran visuel moderne dans l'esprit du Pro-C 3 montrant courbe seuil et ratio, réduction de gain en direct, niveaux d'entrée et de sortie. Les deux ensemble, pas l'une ou l'autre.
- **Égaliseur moderne** : analyseur de spectre en temps réel pendant la lecture, avant et après, repérage des fréquences dominantes.
- **Limiteurs** : écran visuel montrant l'écrêtage des pics en direct.
- **Multibandes** : affichage strictement fidèle au traitement réel, bandes, solo et bypass des bandes.
- **Imageurs stéréo** : visualisation de l'image en temps réel.
- **Analyseur** : modules combinables, plusieurs affichés en même temps.

### 17.4 Retirer le générique

L'« 4-Band Equaliser » générique à curseurs, en anglais, disparaît du parcours utilisateur. Il est remplacé par EQ Pro D 4 avec analyseur temps réel et par EQ 31 bandes. Ne pas exposer les plugins génériques du moteur avec interface en anglais dans le parcours vocal. Les anciennes sessions qui l'utilisent restent ouvrables, sans perte silencieuse.

### 17.5 Familles

1. **Voix**
2. **Égaliseurs**
3. **Dynamique**, limiteurs et compresseurs parallèles compris
4. **Multibande**, famille séparée de la Dynamique
5. **Espace** : reverbs, delays, imageurs stéréo
6. **Couleur** : saturations et tranches de console
7. **Mesure et aide**, noms en anglais

---

## 18. Famille Voix

Noms validés par Doc le 17 décembre 2026 :

**Chaîne vocale, Préampli, Mic Mod, Clean Doc, De-Plosive, De-Click, Vocal Ride, Doubleur, De-Reverb.**

### 18.1 Chaîne vocale

La chaîne voix complète en un seul plugin. Combiner les points forts de :

- **Nectar** : l'assistant écoute la voix, détecte tonalité, sifflantes et dynamique, propose la chaîne. Le plus intelligent.
- **StudioVerse** : chaînes toutes prêtes par style et par rôle, en un clic. Le plus rapide pour démarrer.
- **VocalChain de Cubase** : simplicité, légèreté, intégration. Le plus pratique au quotidien.

Notre plus : français par défaut, pensé pour la façon de travailler de Doc, validation avant chaque changement.

Exigences :

- assistant qui écoute et propose ;
- chaînes d'usine par style et par rôle : lead, double, backs, chœurs, ad-libs, parole claire, afrobeat, etc. ;
- **Doc valide avant application** ;
- chaque réglage modifiable individuellement, bouton par bouton ;
- modules attendus : nettoyage, EQ coupe-bas, boue, présence et air, de-esser, compresseur, saturation et chaleur, sortie, plus accès aux autres outils voix ;
- face avant type rack professionnelle, gros boutons, aiguille VU, écran visuel temps réel, typographie soignée. L'ancienne interface « DOC ART Voix », jugée trop IA et amateur par Doc, doit être refondue à ce niveau ;
- nom simple dans l'interface : **Chaîne vocale**, sans préfixe systématique.

### 18.2 Préampli

Préamplis à caractères distincts, dans la famille Voix, après Mic Mod :

- chaleur, présence, saturation douce ;
- caractères dans l'esprit des grandes références Neve, API, Avalon, Universal Audio, sans copie de marque ;
- le micro donne la couleur de départ, le préampli donne le caractère, ensuite EQ et compresseur travaillent proprement ;
- gain d'entrée, niveau de sortie, comparaison à niveau compensé.

### 18.3 Mic Mod

Voir section 26 : changer le caractère du micro, pour **n'importe quel micro source**.

### 18.4 Clean Doc

Nettoyage fin de la voix, dans l'esprit d'iZotope RX :

- clics de bouche, salive, respirations trop fortes ;
- bruit de fond, ronronnement, souffle, bourdonnement ;
- concentration sur la voix principale dominante, réduction des bruits autour ;
- réglages d'intensité et de protection de la voix ;
- aperçu, validation, annulation ;
- aucun résultat inventé : le traitement doit être réel et mesurable.

### 18.5 De-Plosive

Contrôle des plosives « P » et « B », dans l'esprit d'iZotope RX De-plosive. Doc cite « RX 12 » comme référence de niveau. Détection des coups d'air, réduction précise sans éteindre la voix, aperçu et validation.

### 18.6 De-Click

Suppression des clics et bruits de bouche, dans l'esprit d'iZotope RX De-click. Précision sans manger les consonnes utiles, aperçu et validation.

### 18.7 Vocal Ride

Niveleur vocal automatique, dans l'esprit de Waves Vocal Rider :

- monte et baisse le volume de la voix automatiquement pour qu'elle reste au bon niveau ;
- écriture possible de l'automation de volume, modifiable par Doc ;
- cible de niveau, vitesse, limites de correction réglables ;
- validation avant application de l'automation écrite.

### 18.8 Doubleur

Doubleur de voix :

- épaissir lead et chœurs ;
- décalage gauche et droite, léger retard et désaccord contrôlés ;
- largeur et intensité réglables ;
- contrôle de compatibilité mono ;
- presets par rôle.

### 18.9 De-Reverb

Réduction de la réverbération de pièce :

- rendre une voix enregistrée dans une pièce plus sèche et plus proche ;
- intensité réglable, protection de la voix ;
- aperçu, validation, annulation.

---

## 19. Famille Égaliseurs

Noms décidés par Doc le 17 décembre 2026 :

**EQ Pro D 4, EQ 31 bandes, Pultec, API, Neve, SSL.**

L'égaliseur dynamique est rangé dans la famille Multibande, section 21.

### 19.1 EQ Pro D 4

L'égaliseur moderne, même caractère que Pro-Q, poussé plus loin :

- **analyseur de spectre en temps réel pendant la lecture**, fréquences qui bougent derrière la courbe ;
- **avant et après** ;
- repérage des fréquences dominantes et de celles qui ressortent trop ;
- filtres passe-haut et passe-bas, bandes paramétriques, fréquence, gain, largeur ou Q, courbes, modes de filtrage adaptés ;
- **bandes dynamiques** ;
- **suivi de la hauteur de la voix**, pitch tracking dans l'esprit de SurferEQ : l'EQ détecte la note chantée et déplace ses bandes avec la voix, pour toujours travailler au bon endroit, par exemple calmer les harmoniques dures quelle que soit la note ;
- **option Match**, dans l'esprit de Nectar et Ozone : donner une voix ou un titre de référence, analyser son équilibre de fréquences, proposer une courbe d'EQ qui rapproche le son de la référence. Proposition validée par Doc ;
- contrôle du niveau, comparaison A/B à niveau compensé, presets ;
- lien avec la suppression des résonances, Soothe1 ;
- courbe affichée conforme à la réponse mesurée.

Références du cahier général : FabFilter Pro-Q 4, Sonnox Oxford EQ.

### 19.2 EQ 31 bandes

Égaliseur graphique 31 bandes, curseurs par fréquence, dans l'esprit de l'EQ graphique 31 bandes vu en formation par Doc. En plus de l'EQ moderne, pas à sa place. Presets, bypass, niveau de sortie.

### 19.3 Égaliseurs analogiques : Pultec, API, Neve, SSL

Caractères de couleur distincts, caractère sonore réel et pas seulement une courbe graphique :

- **Pultec** : chaleur, graves et aigus musicaux, air band à étudier ;
- **API** : punch et présence ;
- **Neve** : chaleur et densité ;
- **SSL** : précision de console.

Références du cahier général : égalisation de type Pultec, type Maag, et référence « Mag EQ » à préciser techniquement avant implémentation. Point signalé en section 34.

---

## 20. Famille Dynamique

Noms décidés par Doc le 17 décembre 2026, sans le mot « esprit » pour les types connus :

**Comp Pro, SSL, 1176, Opto, LA-2A, ASA-6A, Vari-Mu, D-Comp, Gate, De-Esser, Soothe1.**

**Limiteurs : L-Pro, Limit 2, Maxim, Limiter, SoftLimit.**

**Compresseurs parallèles dédiés : MV2, Parallèle Comp, Devil Doc.**

Tous les compresseurs : aiguille VU-mètre et écran visuel temps réel, bouton Mix parallèle, paramètres adaptés à leur fonction réelle : seuil, ratio, attaque, relâchement, coude, gain de compensation, mix, sidechain lorsque disponible, réduction de gain, sortie.

### 20.1 Comp Pro

Le compresseur moderne, référence Pro-C 3 : écran visuel, courbe seuil et ratio, réduction de gain en direct, niveaux entrée et sortie, sidechain, mix parallèle, précision complète.

### 20.2 SSL

Compresseur bus type SSL : coller les chœurs, les groupes et le mix. Face avant rack soignée, aiguille VU, écran visuel, couleurs personnalisables. Doc a aimé la couleur de l'image SSL générée le 17 décembre 2026.

### 20.3 1176

Compresseur FET type 1176, rapide et agressif, parfait sur le lead. Références CLA-76 et Universal Audio 1176 pour la disposition et le comportement.

### 20.4 Opto et LA-2A

- **Opto** : compression optique douce et musicale.
- **LA-2A** : nommé clairement, à côté de Opto, avec son aiguille VU-mètre légendaire. Références Universal Audio LA-2A et CLA-2A.
- Référence complémentaire du cahier général : Tube-Tech CL 1B.

### 20.5 ASA-6A

Compresseur à lampes ASA-6A, **dans la famille Dynamique avec les autres compresseurs**, décision de Doc. Neuvième référence dynamique du cahier V6.

### 20.6 Vari-Mu

Caractère Vari-Mu, chaleur et colle, dans l'esprit des grandes références type Fairchild.

### 20.7 D-Comp

Référence Renaissance Compressor de Waves : simple, musical, très utilisé sur la voix depuis des années.

### 20.8 Autres caractères du cahier général

À étudier et développer selon le type, sans copier code ni interface protégée :

- caractère polyvalent type Distressor, Empirical Labs ;
- voix simplifiée type Renaissance Vox, Waves ;
- références citées : Waves DS5, Softube Drawmer 1973, Softube Smart Comp 2 ;
- expansion, contrôle des transitoires, compression douce, rapide, transparente, de bus.

### 20.9 Gate

Un seul gate fusionnant les points forts de :

- **Pro-G, FabFilter** : écran visuel, précision ;
- **NS1, Waves** : mode simple un bouton pour la voix, le bruit de fond disparaît ;
- **C1, Waves** : gate et expander classique.

Nom dans l'interface : **Gate**, tout court. Gate et expander, mode simple et mode précis, très avancé.

### 20.10 De-Esser

Un seul de-esser fusionnant les points forts de :

- **Pro-DS, FabFilter** : écran visuel, précision sur les « S » ;
- **e2deesser, Eiosis** : transparence sur la voix ;
- **DeEsser et Renaissance DeEsser, Waves** : simplicité ;
- **Weiss Deess, Softube** : haut de gamme ;
- **Sonnox SuprEsser** : précision par fréquences.

Nom dans l'interface : **De-Esser**, tout court. Écran visuel, transparence, précision par fréquences, très avancé.

### 20.11 Soothe1

Résonances dynamiques de la voix. Référence unique : **soothe**, poussée plus loin.

- détection des résonances dures en temps réel ;
- apaisement sans éteindre la voix ;
- écran visuel montrant ce qui est calmé ;
- intensité, zones de fréquences, sélectivité réglables ;
- nom dans l'interface : **Soothe1**. Correction de Doc : pas Soothe3.

### 20.12 Limiteurs

Écran visuel montrant l'écrêtage des pics en direct, True Peak, très avancés :

- **L-Pro** : référence Pro-L de FabFilter renversée, écran visuel, mastering moderne ;
- **Limit 2** : référence L2 de Waves, classique simple et efficace ;
- **Maxim** : référence Ozone Maximizer, modes intelligents ;
- **Limiter** : référence Invisible Limiter, transparence ;
- **SoftLimit** : référence Weiss chez Softube, haut de gamme, nom tout attaché.

Objectif commun : écran visuel de Pro-L, simplicité du L2, transparence de l'Invisible.

### 20.13 Compression parallèle

- Envois parallèles déjà prévus dans la console, Parallel Comp nommé dans le panneau des envois.
- **Bouton Mix parallèle dans chaque compresseur**, pour mélanger voix compressée et voix naturelle directement dans le plugin.
- Compresseurs parallèles dédiés, séparés, avec les noms de Doc :
  - **MV2** : remonter les détails faibles de la voix sans écraser les forts ;
  - **Parallèle Comp** : compression parallèle créative, accès rapide ;
  - **Devil Doc** : compression parallèle agressive et colorée. Correction de Doc : Devil Doc, D-O-C, pas Devil Dog.

---

## 21. Famille Multibande

Famille **séparée de la Dynamique**, décision de Doc, pour s'y retrouver.

Noms décidés par Doc :

**Doc C4, Doc C6, MB Pro, égaliseur dynamique, saturation multibande.**

Références de niveau visé : Waves C4, Waves C6, FabFilter Pro-MB, Ozone Dynamics, Melda Dynamic MB. Aucune copie de marque ni d'interface protégée dans le code et les faces.

Fonctions :

- création et réglage des bandes, fréquences de séparation ;
- compression par bande, expansion lorsque disponible ;
- seuils, attaque, relâchement, ratio, gain par bande ;
- **sidechain par bande**, dans l'esprit du C6 ;
- solo et bypass des bandes ;
- affichage des courbes fidèle au traitement réel ;
- contrôle global, presets, automation ;
- **égaliseur dynamique** : EQ qui ne travaille que quand la fréquence dépasse ;
- **saturation multibande** : chaleur par zones, sans salir les graves ;
- de-esser multibande à étudier : contrôler les « S » précisément par zones.

---

## 22. Famille Espace : reverbs, delays, stéréo

### 22.1 Reverbs

Noms décidés par Doc :

**Vintage Verb, R Pro D, Lexi Doc, D-Reverb, Alti-D Verb.**

- **Vintage Verb** : référence Valhalla VintageVerb, simple et musicale.
- **R Pro D** : référence FabFilter Pro-R, moderne, écran visuel, contrôle par fréquences. Correction de Doc : R Pro D, pour la distinguer de EQ Pro D 4.
- **Lexi Doc** : référence Lexicon, la profondeur des grands studios.
- **D-Reverb** : référence Waves H-Reverb, complète, EQ et dynamique intégrés à étudier.
- **Alti-D Verb** : reverb à convolution, vrais lieux, référence Altiverb.

Objectif commun : musicalité de Valhalla, écran visuel de Pro-R, profondeur de Lexicon, toujours pousser très avancé.

Types à prévoir : Room, Hall, Plate, Spring, Cathedral, Ambience, courte, longue, créative. Référence complémentaire du cahier général : Baby Audio Crystalline.

Réglages :

- pré-délai, decay, taille, diffusion, amortissement, réflexions précoces ;
- wet et dry, filtrage, largeur stéréo ;
- **synchronisation au tempo et Tap Tempo** : absents dans l'audit, à réaliser ;
- tempo de session récupéré automatiquement lorsque c'est pertinent, réglage manuel toujours possible ;
- **environ 120 presets de reverb visés**, modifiables ;
- sauvegarde des paramètres, automation.

### 22.2 Delays

Noms décidés par Doc :

**Echo Sexy, Doc Delay, DAVless, Doc Halla Delay, Lexicon.**

- **Echo Sexy** : référence EchoBoy de Soundtoys, dizaines de caractères, bande, analogique, numérique.
- **Doc Delay** : référence H-Delay de Waves, simple et musical, filtre et modulation.
- **DAVless** : référence Timeless de FabFilter, moderne, écran visuel, précis. Orthographe de Doc : D-A-V-less.
- **Doc Halla Delay** : référence Valhalla Delay, créatif et propre.
- **Lexicon** : tout court, référence Lexicon PCM 42, la légende des grands disques.

Objectif commun : caractères d'EchoBoy, simplicité du H-Delay, écran visuel de Timeless.

Types : simple, stéréo, ping-pong, slapback, court, long, synchronisé au tempo, créatif. Familles à compléter d'après l'audit : freeze, reverse, pitch, multi-tap, à étudier sans promettre avant test.

Réglages : temps, synchronisation BPM, Tap Tempo, feedback, filtrage, wet et dry, largeur stéréo, panoramique des répétitions, intensité des répétitions, modulation, automation, presets éditables.

### 22.3 Imageurs stéréo

Noms décidés par Doc :

**D1, Imager, Stéréo, Docteur, Wider, Stéréo 1.**

- **D1** : référence S1 de Waves, élargir, rotation, asymétrie.
- **Imager** : référence Ozone Imager d'iZotope, largeur par bandes de fréquences, visualisation claire.
- **Stéréo** : référence StageOne de Leapwing, haut de gamme, propre, sans déformer.
- **Docteur** : référence DrMS de Mathew Lane, précision mastering.
- **Wider** : gardé comme ça, élargir sans problème de phase.
- **Stéréo 1** : référence StereoSavage, complet et créatif.

Fonctions communes :

- élargir ou rétrécir l'image stéréo ;
- largeur par bandes ;
- rotation, asymétrie gauche et droite ;
- contrôle de compatibilité mono ;
- visualisation de l'image en temps réel ;
- but vocal : les chœurs et backs prennent de la place sans écraser le lead au centre.

---

## 23. Famille Couleur : saturations et tranches de console

### 23.1 Saturations

Noms décidés par Doc :

**Decapi, Sat, Black HG-2, Satu, Doc 37, VSM-3.**

- **Decapi** : référence Decapitator de Soundtoys, cinq caractères analogiques, de la chaleur à la distorsion.
- **Sat** : référence Saturn de FabFilter, moderne, multibande, écran visuel.
- **Black HG-2** : lampes, mastering, densité.
- **Satu** : référence Culture Vulture, légende hardware très musicale.
- **Doc 37** : référence J37, saturation de bande, son des grands disques. Références complémentaires : Studer, Kramer Tape.
- **VSM-3** : gardé comme ça, saturation de mastering précise de Vertigo Sound : harmoniques, chaleur et densité, choix des fréquences à saturer avec filtres, sans salir tout le mix.

Objectif commun : caractères de Decapitator, bandes de Saturn, lampes du Black Box, très avancés, mix parallèle et niveau compensé.

### 23.2 Tranches de console

Tout-en-un comme sur une vraie console : préampli, égaliseur, compresseur, gate et de-esser dans un seul plugin, dans le bon ordre.

Noms décidés par Doc :

**SSL E, SSL G, Neve, API Vision, Omni Doc.**

- **SSL E** et **SSL G** : le son des hits, tranches de console SSL.
- **Neve** : chaleur légendaire, références 1073 et 1081.
- **API Vision** : punch des voix et des drums.
- **Omni Doc** : tranche moderne et modulaire, référence Scheps Omni Channel renommée au nom de Doc. Modules déplaçables dans l'ordre voulu, saturation et limiteur intégrés, tout visible d'un coup sans ouvrir dix fenêtres. Couteau suisse de la voix.

Les préamplis à caractères distincts de la famille Voix, section 18.2, alimentent aussi ces tranches.

---

## 24. Famille Mesure et aide

Noms en anglais, décision de Doc :

**Analyzer, Reference, Voice Assistant, Mastering Assistant.**

Références : SuperVision, REFERENCE, Metric AB, Nectar, Ozone Master Assistant, Logic Mastering Assistant.

### 24.1 Analyzer

Analyseur de mesure complet, dans l'esprit de SuperVision de Steinberg. Il ne change pas le son, il le regarde et le mesure.

Modules combinables, plusieurs affichés en même temps, fenêtre épinglable :

- niveau en dB, Peak et True Peak ;
- loudness LUFS ;
- RMS ;
- spectre fréquentiel et spectrogramme ;
- corrélation de phase et image stéréo ;
- largeur stéréo ;
- dynamique ;
- forme d'onde ;
- historique des mesures lorsque c'est pertinent.

Modes : temps réel, fichier audio, piste, master, comparaison avant et après.

Fiabilité : valeurs calculées depuis le signal réel, unités, méthodes de mesure et périodes d'intégration clairement affichées. Aucune mesure fictive.

Note de nom : **Analyzer**, en anglais, confirmé par Doc le 17 décembre 2026 au soir, comme toute la famille Mesure et aide.

### 24.2 Reference

Comparer le mixage en cours avec des fichiers audio de référence, dans l'esprit de REFERENCE et Metric AB :

- importer plusieurs références, les organiser, les renommer, les sélectionner ;
- les écouter, passer rapidement de l'une à l'autre ;
- régler leur niveau d'écoute, les activer ou désactiver ;
- **comparaison à niveau égalisé**, pour qu'une différence de volume ne trompe pas l'oreille ;
- comparer niveau, spectre, dynamique, image stéréo et largeur ;
- la référence n'est pas modifiée par les traitements du mixage, sauf choix explicite de Doc ;
- extension majeure : étudier une voix de référence et proposer la chaîne complète, section 25.3.

### 24.3 Voice Assistant

Voir 25.1.

### 24.4 Mastering Assistant

Voir 25.2 et section 27.

---

## 25. Assistants et voix de référence

Règle commune : **l'assistant propose, Doc valide avant application, chaque réglage reste modifiable individuellement.** Comparaison avant et après à volume égal. Aucune boîte noire, aucune mesure inventée.

### 25.1 Voice Assistant

Dans l'esprit de l'assistant Nectar, poussé plus loin :

- écouter la voix de Doc ;
- détecter tonalité proposée, sifflantes, dynamique, bruits, résonances, espace ;
- proposer une chaîne vocale complète : nettoyage, Mic Mod et Préampli si utile, EQ, De-Esser, compression, saturation, envois reverb et delay ;
- proposer des chaînes par style et par rôle, dans l'esprit de StudioVerse ;
- simplicité et légèreté dans l'esprit de VocalChain ;
- expliquer simplement chaque proposition ;
- Doc valide, ajuste bouton par bouton, ou refuse.

L'assistant actuel, limité au mix et au master d'après l'audit, doit être étendu à la voix.

### 25.2 Mastering Assistant

Dans l'esprit du Mastering Assistant de Logic Pro, découvert par Doc le 17 décembre 2026, poussé plus loin. Détail en section 27.

### 25.3 Étudier cette voix : copier le son d'une voix de référence

Idée de Doc.

Situation : Doc écoute une chanson, le mix de la voix lui plaît beaucoup. Il isole la voix de son côté, en stems, puis donne cette voix mixée au logiciel. Le logiciel l'étudie et propose un rendu proche sur la voix de Doc.

Utilisation :

1. Doc place la voix de référence isolée sur une piste.
2. Clic droit sur la piste.
3. Option **« Étudier cette voix »**.
4. Doc choisit la piste de sa propre voix à traiter.
5. Le logiciel étudie la référence et propose le traitement.
6. Doc valide avant application, ajuste chaque réglage, ou refuse.

Analyse complète demandée :

- égalisation ;
- dynamique et compression ;
- saturation et couleur ;
- espace : reverb, delay, largeur stéréo ;
- **inserts probables** ;
- **envois probables**, reverb et delay ;
- **automation probable**, par exemple montées de reverb ou de volume ;
- chaîne complète proposée dans la session de Doc.

Limites honnêtes à afficher simplement : le logiciel propose un rendu proche, il ne recopie pas l'enregistrement de référence et ne peut pas garantir le même résultat sur une autre voix, un autre micro ou une autre pièce. Aucune copie de l'enregistrement d'origine.

Cette fonction appartient à la famille Mesure et aide, comme extension de Reference : au lieu de seulement comparer, elle étudie et propose.

---

## 26. Mic Mod : changer le caractère du micro

### 26.1 Objectif

Modifier le caractère tonal d'une prise de voix pour s'approcher de différentes signatures de microphones.

**Décision de Doc : n'importe quel micro source, pas seulement son RØDE**, dont le modèle exact reste à préciser. Un ami avec un autre micro doit pouvoir l'utiliser.

### 26.2 Références sonores à étudier

- Sony C-800G.
- Neumann.
- Sonorités de microphones proposées par Universal Audio.
- Disposition dans l'esprit de Mic Mod.

### 26.3 Fonctions

- Sélection du profil source : le micro réellement utilisé, parmi une liste large, avec possibilité de profil neutre ou inconnu.
- Sélection du profil cible.
- Adaptation fréquentielle et caractère tonal.
- Gestion de la proximité lorsque techniquement possible.
- Réglage de l'intensité.
- Contrôle de niveau, comparaison Original et Modeled à niveau compensé, bypass.
- Presets éditables, automation, sauvegarde d'état.

### 26.4 Exigences

- Vrai traitement audio, mesurable.
- Ne pas prétendre reproduire parfaitement les caractéristiques physiques d'un microphone réel.
- Qualité évaluée par tests audio et comparaisons contrôlées, puis validation par Doc sur sa vraie voix et son vrai micro.
- Place dans la chaîne : avant le Préampli, qui donne ensuite le caractère.

---

## 27. Mastering

### 27.1 Contrôle final

- Mesure de niveau, LUFS, True Peak.
- Contrôle de la dynamique, du spectre, de la stéréo et de la phase.
- Limitation avec les limiteurs de la famille Dynamique.
- Comparaison avec les références à niveau égalisé.
- Préparation à l'export.
- Cible de départ configurable, par exemple **-14 LUFS et -1 dBTP**, proposée comme point de départ et jamais imposée comme norme universelle.
- Recommandations toujours modifiables, jamais appliquées sans validation de Doc.

### 27.2 Mastering Assistant très avancé

Dans l'esprit du Mastering Assistant de Logic Pro et de l'Ozone Master Assistant, poussé plus loin :

- analyse du mix ;
- proposition complète : égaliseur, compression, largeur stéréo, limiteur, loudness ;
- **LUFS et True Peak mesurés, jamais inventés** ;
- styles par genre, **dont afrobeat**, par exemple propre, punchy, lampes ;
- comparaison avant et après **à volume égal**, pour ne pas se faire tromper par le volume ;
- validation par Doc avant application ;
- chaque réglage modifiable individuellement ;
- rapport simple : ce qui a été proposé, ce qui a été appliqué, mesures avant et après.

---

## 28. Export

### 28.1 Formats

- WAV.
- AIFF.
- FLAC.
- **MP3 ou WAV, au choix de Doc à l'export** : confirmé par Doc le 17 décembre 2026 au soir. Le MP3 doit donc être réalisé en plus du WAV, avec le choix du format bien visible dans la fenêtre d'export.

État actuel : export pro déjà présent à l'étape 8, WAV / AIFF / FLAC jusqu'à 96 kHz, groupes et retours d'effet, rapport d'export.

### 28.2 Réglages d'export

Doc choisit :

- fréquence d'échantillonnage ;
- profondeur de bits ;
- format ;
- normalisation ;
- cible LUFS lorsque souhaitée ;
- plafond True Peak ;
- fichier de destination et nom du fichier.

### 28.3 Types d'export

- Mixage complet.
- Pistes ou groupes lorsque pris en charge.
- Régions ou sélections lorsque pris en charge.
- Rendu de piste propre et gel de piste, section 11.4.

### 28.4 Vérification

- Indication de progression et gestion des erreurs.
- Vérification du fichier généré, relu et mesuré.
- Rapport d'export.
- L'export correspond au vrai signal traité.
- Aucune conversion ou normalisation annoncée si elle n'a pas réellement été effectuée.

---

## 29. Sauvegarde, récupération et compatibilité

Protéger le travail de Doc :

- sauvegarde manuelle ;
- autosave configurable ;
- récupération après incident, proposée à l'ouverture ;
- gestion des versions de projet ;
- détection des fichiers manquants ;
- gestion des médias et vérification d'intégrité ;
- sauvegarde des paramètres des plugins, routages et automations ;
- fermeture sécurisée ;
- un incident de plugin ne doit pas entraîner inutilement la perte de toute la session ;
- anciens projets toujours exploitables après évolution du logiciel ;
- migrations de format contrôlées et documentées ;
- anciennes sessions utilisant l'ancien égaliseur générique toujours ouvrables, sans perte silencieuse ;
- presets personnels jamais écrasés silencieusement.

---

## 30. Performance et stabilité

### 30.1 Moteur audio

Priorités : faible latence, stabilité, buffers efficaces, processeur et mémoire maîtrisés, lecture et enregistrement multipiste, gestion des plugins, synchronisation.

### 30.2 Fil audio temps réel

Éviter dans le fil audio :

- opérations bloquantes ;
- allocations mémoire non maîtrisées ;
- accès disque non maîtrisés ;
- opérations d'interface graphique ;
- traitements imprévisibles.

Lissage sans clic des paramètres continus, déjà réalisé en local à l'étape 9. Indicateur processeur et décrochages, latence affichée.

### 30.3 Plugins défaillants

Gestion des erreurs de plugins : un plugin défaillant ne doit pas compromettre inutilement toute la session.

### 30.4 Matériel

Tester différents buffers et fréquences d'échantillonnage, surveiller processeur et mémoire, valider sur la vraie carte son de Doc. La stabilité passe avant l'ajout de fonctions visuellement impressionnantes.

### 30.5 Qualité des traitements

Contrôler pour chaque processeur :

- réponse fréquentielle ;
- gain ;
- comportement dynamique ;
- distorsion et bruit ;
- stabilité numérique ;
- comportement en bypass ;
- gestion des canaux ;
- fréquences d'échantillonnage et buffers différents.

Résultats mesurables et reproductibles. Coût processeur connu pour chaque processeur.

---

## 31. Plugins indépendants VST3 et AU

Étape 10 du projet. À réaliser après les familles natives, par plugin pilote puis famille par famille.

### 31.1 Exigence fondamentale

Les plugins natifs DOC ART ne doivent pas vivre uniquement dans DOC ART STUDIO. Chaque effet natif doit aussi pouvoir être compilé et distribué comme plugin indépendant, utilisable dans d'autres logiciels compatibles, par exemple Cubase et Logic Pro.

### 31.2 Formats

- **VST3** : macOS et Windows.
- **Audio Units, AU** : macOS.

### 31.3 Architecture commune

- Cœur de traitement partagé entre DOC ART STUDIO, VST3 et AU.
- Interfaces hôtes séparées du cœur.
- Adaptateurs et cibles de compilation distincts.
- La version autonome du logiciel n'est pas un plugin : chaque effet possède une vraie compilation indépendante.

### 31.4 Fonctionnement indépendant

Un plugin DOC ART fonctionne dans une autre DAW sans que DOC ART STUDIO soit ouvert. Il possède :

- son propre identifiant et son propre nom, celui décidé par Doc ;
- ses paramètres et son interface, thèmes et 10 couleurs compris ;
- ses presets ;
- la sauvegarde de son état ;
- la compatibilité avec l'automation de l'hôte ;
- une gestion correcte de son cycle de vie.

### 31.5 Installation

- Emplacements standards des plugins.
- Détection par les scanners des logiciels hôtes.
- Vérification de compatibilité, gestion des versions, désinstallation propre.
- Conservation des presets personnels lorsque Doc le souhaite.

### 31.6 Tests externes obligatoires

La compatibilité ne se déclare jamais parce qu'un plugin fonctionne dans DOC ART STUDIO. Chaque format est testé dans des hôtes externes compatibles :

- chargement et fermeture ;
- traitement audio ;
- automation ;
- sauvegarde de session et restauration des paramètres ;
- presets ;
- changement de fréquence d'échantillonnage ;
- gestion des buffers ;
- stabilité ;
- interface graphique.

---

## 32. Phases de réalisation

Ordre validé. Ne pas recommencer ce qui est déjà correctement développé. Chaque phase se termine par compilation, tests automatisés, tests fonctionnels et compte rendu, avant de passer à la suivante.

Choix immédiat laissé à Doc le 17 décembre 2026 au soir : commencer par la correction légère de l'écoute en direct de l'éditeur de justesse, retestable tout de suite, ou par la phase Dynamique complète, plus grosse et plus consommatrice. Prévenir Doc du coût avant tout gros chantier, car il veut ménager sa limite.

### Phase 0 — Base saine et audit différentiel

- Comparer ce cahier complet au code réel, section par section.
- Classer chaque fonction : VALIDÉE, À AMÉLIORER, À CORRIGER, À DÉVELOPPER, À VÉRIFIER.
- État Git, branche `studio-voix`, commits et patchs locaux étape 9 et Bibliothèque.
- Compilation et nombre exact de tests réussis.
- Liste des contradictions et décisions à trancher, section 34.
- Base sauvegardée, aucune fonction existante supprimée.

État : étape 0 déjà terminée le 17 décembre 2026, release étape 8 publiée, 554 tests sur 554. À refaire seulement en audit différentiel contre ce cahier fusionné.

### Phase 1 — Étape 9 moteur : valider et publier

- Étape 9 déjà terminée en local, 574 tests sur 574 : ne pas la refaire.
- La valider sur la vraie carte son de Doc en multipiste.
- La publier dès que la voie de publication GitHub est débloquée, sans redemander à Doc une autorisation déjà répétée.
- Après tout envoi touchant `build.yml`, attendre la fin de fabrication avant tout autre envoi, suivre la fabrication jusqu'à la release et vérifier le rapport Apple Silicon.

### Phase 2 — Fondations : projet vide, enregistrement, édition de base

- Projet neuf totalement vide vérifié, modèles uniquement sur demande.
- Format `.docart`, compatibilité anciens projets, migrations contrôlées.
- Autosave, récupération, fichiers manquants, intégrité des médias.
- Transport réel, lecture, enregistrement multipiste, monitoring, entrées et sorties.
- Buffers, fréquences, latence mesurée et affichée.
- Corrections de test : hauteur des pistes, prises en boucle sans pistes automatiques ni déplacements liés, coupe automatique des silences avec validation.
- Interface : barre de menus complète, barre d'outils, règle mesures / secondes / échantillons / timecode, inspecteur, couleurs piste et morceau, menus clic droit, bloc-notes paroles.

Porte de sortie : projet vide vérifié, ancien projet rouvert, enregistrement et lecture testés, récupération testée, régression réussie.

### Phase 3 — Édition, prises et montage

- Import, déplacement, découpe, duplication, copie, collage, fondus, édition non destructive.
- Boîte à outils complète avec raccourcis.
- Formes d'onde réelles, annuler et rétablir fiables.
- Voies de prises : conservation, écoute, comparaison, sélection, renommage, descente manuelle vers piste indépendante.
- Montage des meilleures parties par segments, transitions, limites ajustables, prévisualisation.
- Rendu de piste propre, gel et dégel.
- Ralentir le projet pour chanter, hauteur conservée.
- Prises originales toujours accessibles.

### Phase 4 — Console, routage, groupes et automation

- Fader, panoramique, mute, solo, record, monitoring, vu-mètres réels.
- Disposition inserts à gauche, envois à droite, EQ intégré au centre.
- Inserts : ajout, suppression, ordre, bypass, interface, sauvegarde.
- Panneau des envois détaillé : noms, niveaux, pré et post-fader, copie, automation du niveau, envois casque.
- Groupe direct depuis pistes sélectionnées, groupe d'effets, supprimer les pistes inutilisées avec compte exact.
- Routage clair, sauvegardé, restauré. Compression parallèle.
- Vue du canal sélectionné et inspecteur complet.
- Dim Solo configurable.
- Automation complète : lecture, écriture, points, courbes, copie, édition précise, volume, panoramique, envois, bus, master, paramètres de plugins, supprimer, activer et désactiver sans perdre les courbes.
- Sidechain externe.
- Fenêtres de plugins épinglées, plusieurs en même temps.

Porte de sortie : session de mixage complète sauvegardée puis restaurée à l'identique, automation relue correctement, aucun bus créé dans une session vide.

### Phase 5 — Bibliothèque : presets, collections, chaînes, Browser

Déjà terminée en local, 596 tests sur 596 : valider contre ce cahier, compléter, ne pas reconstruire.

- Catégories par familles et par rôles vocaux.
- Création, renommage, duplication, suppression, favoris, recherche, import, export.
- Collections personnelles, versions de presets, compatibilité anciens réglages.
- Chaînes vocales éditables, chaînes d'usine par style et rôle, jamais créées automatiquement dans une session vide.
- Browser et Média : audio, beats, plugins, presets, chaînes, références, projets récents, préécoute réelle.

Porte de sortie : presets personnels jamais écrasés silencieusement, import et export testés, préécoute fonctionnelle.

### Phase 6 — Dynamique, limiteurs, gate, de-esser, résonances, parallèles

Un processeur par session de travail, architecture commune d'abord :

- paramètres, automation, presets, sauvegarde d'état, meters, réduction de gain ;
- sidechain, mix parallèle, bypass propre, compensation de niveau ;
- aiguille VU et écran visuel temps réel sur tous les compresseurs ;
- tests communs : réponse, gain, stabilité, bruit, distorsion, buffers, fréquences.

Caractères, dans un ordre à confirmer avec Doc :

- Comp Pro moderne ;
- SSL bus ;
- 1176 FET rapide ;
- Opto et LA-2A doux ;
- ASA-6A lampes, dans la Dynamique ;
- Vari-Mu ;
- D-Comp ;
- caractères complémentaires du cahier général : Distressor, Renaissance Vox, DS5, Drawmer 1973, Smart Comp 2, transitoires, expansion ;
- Gate fusionné ;
- De-Esser fusionné ;
- Soothe1 résonances ;
- limiteurs L-Pro, Limit 2, Maxim, Limiter, SoftLimit ;
- parallèles dédiés MV2, Parallèle Comp, Devil Doc.

Porte de sortie : chaque processeur mesuré, automatisable, sauvegardable, stable à plusieurs buffers et fréquences, coût processeur connu, écoute validée par Doc.

### Phase 7 — Multibande

- Doc C4, Doc C6, MB Pro.
- Bandes réglables, crossovers, compression et expansion par bande, solo et bypass des bandes, sidechain par bande.
- Égaliseur dynamique, saturation multibande, de-esser multibande à étudier.
- Affichage fidèle au traitement réel.

### Phase 8 — Égaliseurs et couleur

- EQ Pro D 4 : analyseur temps réel avant et après, fréquences dominantes, bandes dynamiques, suivi de hauteur de la voix, option Match.
- EQ 31 bandes.
- Pultec, API, Neve, SSL analogiques. Référence « Mag EQ » à préciser avant implémentation.
- Retrait de l'égaliseur générique anglais du parcours, anciennes sessions ouvrables.
- Saturations : Decapi, Sat, Black HG-2, Satu, Doc 37, VSM-3.
- Tranches de console : SSL E, SSL G, Neve, API Vision, Omni Doc.
- Préamplis à caractères distincts.

Porte de sortie : courbe affichée conforme à la réponse mesurée, bypass propre, automation et presets testés, refonte visuelle au niveau des références.

### Phase 9 — Tempo central, reverb et delay, stéréo

- Tempo de session, Tap Tempo, synchronisation.
- Reverbs Vintage Verb, R Pro D, Lexi Doc, D-Reverb, Alti-D Verb : Room, Hall, Plate, Spring, Cathedral, Ambience, courte, longue, créative, environ 120 presets.
- Delays Echo Sexy, Doc Delay, DAVless, Doc Halla Delay, Lexicon : simple, stéréo, ping-pong, slapback, court, long, synchronisé, créatif, modulation, filtres.
- Imageurs D1, Imager, Stéréo, Docteur, Wider, Stéréo 1 : largeur par bandes, rotation, asymétrie, contrôle mono, visualisation.

Porte de sortie : changement de tempo sans artefact majeur, queues de reverb et delay correctes, presets et automation sauvegardés.

### Phase 10 — Voix : nettoyage, chaîne vocale, assistants voix

- Clean Doc, De-Plosive, De-Click, De-Reverb, Vocal Ride, Doubleur.
- Chaîne vocale en un plugin : assistant, chaînes d'usine par style et rôle, simplicité, validation.
- Voice Assistant complet.
- Étudier cette voix : analyse d'une voix mixée isolée, proposition de chaîne, inserts, envois et automation, validation.

### Phase 11 — Justesse et alignement

- Détection classique sans IA : hauteur, notes, tonalité proposée jamais imposée.
- Modes Simple, Avancé, Graphique, Live.
- **Écoute en direct pendant le déplacement d'une note**, lecture reflétant les corrections avant application, comparaison avec l'original. Correction prioritaire, possible dès le début si Doc le choisit.
- Vitesse de correction, humanisation, tolérance, formant, vibrato, transitions, hard tune.
- Alignement des doubles et chœurs.
- Presets de justesse éditables.
- Latence réelle mesurée.

Porte de sortie : tests sur signaux synthétiques et vraie voix de Doc, latence connue, aucun paramètre décoratif.

### Phase 12 — Mic Mod

- N'importe quel micro source, profils source et cible, signatures Sony C-800G, Neumann, Universal Audio à étudier.
- Adaptation fréquentielle, caractère tonal, proximité si possible, intensité, niveau.
- Comparaison à niveau compensé, aucune promesse de reproduction parfaite.
- Validation sur vraies voix et vrai micro de Doc.

### Phase 13 — Mesure, référence, mastering, export

- Analyzer à modules combinables épinglable, mesures calibrées.
- Reference à niveau égalisé, plusieurs références organisées.
- Mastering Assistant très avancé, styles dont afrobeat, avant et après à volume égal, validation.
- Contrôle final LUFS, True Peak, dynamique, spectre, stéréo, phase.
- Export **MP3 ou WAV au choix de Doc** (confirmé le 17 décembre 2026 au soir), AIFF, FLAC, mix, pistes, groupes, régions, progression, erreurs, rapport, fichier relu et mesuré.

Porte de sortie : mesures calibrées sur signaux connus, unités et temps d'intégration affichés, aucune valeur fictive, aucune conversion annoncée sans être réelle.

### Phase 14 — Langues, thèmes et finition d'interface

À préparer dès le départ dans l'architecture, à livrer progressivement :

- français par défaut complet ;
- anglais complet et relu ;
- lingala et swahili préparés puis relus par une personne qui parle la langue ;
- autres langues internationales ensuite ;
- thèmes du logiciel, 10 couleurs numérotées par plugin, couleurs pistes et morceaux ;
- direction artistique finale : beau à voir, couleurs comme un vrai artiste, aucun rendu générique.

### Phase 15 — Plugins indépendants VST3 et AU

Ordre obligatoire :

1. Séparer le cœur de traitement partagé des adaptateurs logiciel, VST3 et AU.
2. Choisir un plugin pilote, par exemple un compresseur ou un EQ.
3. Compiler le pilote en VST3 macOS et Windows, AU macOS.
4. Tester dans des logiciels externes compatibles, dont Cubase et Logic Pro lorsque disponibles.
5. Étendre aux autres familles, une par une.
6. Installation standard, détection par les scanners, versions, désinstallation propre.

Porte de sortie : un plugin n'est déclaré compatible que s'il a réellement fonctionné dans un hôte externe.

### Phase 16 — Durcissement, Mac et Windows, distribution

- Les contrôles complets de la section 33.
- Régression complète, longues sessions, charge processeur et mémoire, matériel réel de Doc.
- Validation macOS, dont Apple Silicon, et Windows.
- Packaging, installation, mise à jour, désinstallation.
- Documentation simple en français et compte rendu des limites connues.

### Méthode de travail économe

- Un seul agent écrit le code à la fois. Les autres restent en lecture seule pour explorer, relire ou préparer des tests. Maximum trois agents, zones de fichiers séparées.
- Une session de travail = un livrable cohérent.
- Ne pas recoller tout le cahier à chaque fois : donner la phase, les sections concernées, l'état exact de départ et la branche, les fichiers autorisés, le résultat attendu, les tests qui doivent réussir, et ce qui est hors périmètre.
- Arrêter si la régression échoue, si une décision d'architecture majeure n'est pas couverte par ce cahier, ou si la tâche déborde sur la phase suivante.
- Prévenir Doc avant un gros chantier consommateur. Réponses concises au quotidien.
- Compte rendu à chaque étape : travail effectué, fichiers modifiés, fonctions réellement opérationnelles, compilation et tests avec nombres exacts, problèmes rencontrés, reste à faire, prochaine étape, commit Git.

Réglages de modèle conseillés le 17 décembre 2026 : Opus + Élevé pour audit, architecture, moteur temps réel, traitement sensible et revue finale ; Opus + Moyen pour implémentation bien définie ; Sonnet + Moyen pour interface, Browser, presets, documentation, correction simple ; Haiku pour exploration ; Max à éviter au quotidien.

---

## 33. Critères de validation

### 33.1 Une fonction terminée, c'est

1. **Codée.**
2. **Compilée.**
3. **Testée automatiquement**, avec nombre exact de tests réussis rapporté.
4. Testée fonctionnellement.
5. Sans régression sur les fonctions existantes.
6. **Validée par Doc sur sa vraie voix** quand il s'agit de voix, de micro, de justesse, de nettoyage, de chaîne vocale ou de mastering.

Une compilation réussie ne suffit pas. Distinguer toujours : compilation, tests automatisés, tests de traitement, tests d'intégration, tests fonctionnels, tests Mac et Windows, tests dans les logiciels externes.

Ne jamais annoncer un test réussi sans l'avoir réellement exécuté.

### 33.2 Contrôles minimums

1. Création d'un projet vide.
2. Ouverture d'un ancien projet.
3. Importation audio.
4. Lecture audio.
5. Enregistrement audio.
6. Édition audio.
7. Annuler et rétablir.
8. Voies de prises.
9. Montage des meilleures parties.
10. Console de mixage.
11. Inserts.
12. Envois.
13. Groupes.
14. Bus.
15. Routage.
16. Compression parallèle.
17. Automation, y compris supprimer, activer et désactiver.
18. Presets et collections personnelles.
19. Chaînes vocales.
20. Justesse, y compris écoute en direct.
21. Mic Mod, tout micro source.
22. Références audio et « Étudier cette voix ».
23. Analyzer et mesures calibrées.
24. Sauvegarde.
25. Récupération après incident.
26. Export WAV.
27. Export AIFF.
28. Export FLAC.
29. Chargement des plugins externes dans DOC ART STUDIO.
30. Compatibilité VST3 dans un hôte externe.
31. Compatibilité AU dans un hôte externe.
32. Stabilité macOS, dont Apple Silicon.
33. Stabilité Windows.
34. Hauteur des pistes, couleurs piste et morceau, règle en mesures, secondes, échantillons, timecode.
35. Prises en boucle sans pistes automatiques, descente manuelle indépendante.
36. Coupe automatique des silences sans couper dans la voix.
37. Fenêtres de plugins épinglées, plusieurs en même temps.
38. Thèmes, 10 couleurs par plugin, changement de langue sans casser session ni presets.
39. Rendu et gel de piste, dégel et retour arrière.
40. Ralentissement du projet avec hauteur conservée.

### 33.3 Critères finaux

Le logiciel est suffisamment abouti quand :

- session totalement vide à la création ;
- import, enregistrement et lecture fonctionnels ;
- édition multipiste, prises et montage opérationnels ;
- console, inspecteur, routage et automation opérationnels ;
- sauvegarde et récupération fiables ;
- processeurs natifs réellement fonctionnels, paramètres sauvegardés, presets modifiables ;
- chaînes vocales, justesse et Mic Mod opérationnels et validés sur vraie voix ;
- références, analyseur à mesures réelles, Browser et comparaison utilisables ;
- assistants qui proposent et Doc qui valide ;
- plugins disponibles indépendamment en VST3 Mac et Windows, AU Mac, testés dans des hôtes externes ;
- export fiable et vérifié ;
- pas de bouton décoratif, pas de traitement simulé, pas de fausse mesure ;
- pas de perte injustifiée de fonction existante ;
- régression réussie, stabilité vérifiée sur Mac et Windows ;
- interface belle à voir, couleurs comme un vrai artiste, aucun aspect généré par IA.

---

## 34. Contradictions et points à trancher

Relevés dans les sources, sans invention. À trancher par Doc ou par l'audit différentiel, sans bloquer le reste.

1. **Analyzer** : tranché le 17 décembre 2026 au soir. Doc confirme le nom en anglais **Analyzer**, comme Reference, Voice Assistant et Mastering Assistant. Ne plus lui reposer la question.
2. **Noms de types connus et marques** : Doc a décidé d'enlever le mot « esprit » et de garder SSL, 1176, LA-2A, Pultec, API, Neve, Vari-Mu, Lexicon, Wider, VSM-3, MV2, etc. Le cahier général interdit de copier marques, logos et interfaces protégées. Les noms de Doc sont repris tels quels ici ; les faces et le code doivent rester originaux. Une vérification avant distribution publique serait prudente.
3. **Presets en anglais, interface en français** : les presets de justesse et chaînes d'usine portent des noms anglais, Afrobeat Lead, Clean Speech, alors que la règle est français par défaut. À trancher : garder les noms de presets en anglais comme noms de styles, ou les traduire selon la langue choisie.
4. **MIDI** : le cahier exclut le MIDI et la partition, mais le code actuel exporte les notes en fichier MIDI, sans instrument virtuel. À trancher : retirer cet export, ou le garder comme fonction discrète hors périmètre musical. Rappel de Doc : pas de MIDI ni de partition pour le moment, concentration voix.
5. **Export MP3 ou WAV** : tranché le 17 décembre 2026 au soir. Doc veut le choix à l'export, **MP3 ou WAV**. Le MP3 est donc à réaliser en plus du WAV. Ne plus lui reposer la question.
6. **« Mag EQ »** : référence du cahier général à préciser techniquement avant implémentation, à côté de Maag. Ne pas inventer.
7. **Interface sombre neutre ou couleurs d'artiste** : le périmètre V6 parlait d'interface sombre gris anthracite neutre, sans néons ni dégradés décoratifs. Doc demande ensuite thèmes, couleurs par plugin et direction artistique colorée comme un vrai artiste. Ce cahier fusionne : base sobre possible en thème, thèmes et couleurs au choix de Doc. À valider visuellement par Doc.
8. **Stems** : séparation automatique des stems exclue du logiciel, mais Doc isole une voix de son côté pour « Étudier cette voix ». Ce cahier tranche : pas de séparation intégrée, traitement des fichiers déjà séparés et importés prévu.
9. **Justesse sans IA, assistants intelligents** : la détection de justesse doit rester en traitement classique sans IA, alors que les assistants voix, mastering et référence sont intelligents. Pas de contradiction si les périmètres restent séparés, à garder en tête dans le code et les comptes rendus.
10. **Doublon de section** : l'ancien cahier contient deux sections « J » sur l'éditeur de justesse. Fusionnées ici en section 12.
11. **Ligne parasite** : l'ancien cahier contient, dans la partie reverbs, une ligne de commande de régénération du pack collée par erreur dans le texte. Elle est retirée de ce cahier complet et ne fait pas partie des exigences.
12. **Corrections de noms déjà appliquées** : EQ Pro D devient **EQ Pro D 4** ; R Pro devient **R Pro D** ; convolution devient **Alti-D Verb** ; Soothe3 devient **Soothe1** ; Devil Dog devient **Devil Doc** ; ajout de **D-Comp**, **LA-2A**, **MV2** et **Parallèle Comp** ; **Gate** et **De-Esser** fusionnés ; famille **Multibande** séparée.
13. **Manques connus à vérifier** : rapport Apple Silicon, enregistrement multipiste sur la vraie carte son de Doc, bouton E de tranche, sorties casque dédiées, modèle exact du micro RØDE de Doc, publication GitHub de l'étape 9 et de la Bibliothèque bloquée par refus d'écriture.
14. **Choix du soir du 17 décembre 2026 non tranché** : correction de l'écoute en direct de la justesse d'abord, ou phase Dynamique complète. Doc arrête pour aujourd'hui ; autres plugins éventuels pour une prochaine version ou créés en dehors.

---

## 35. Directive finale

Construire DOC ART STUDIO comme une véritable station de production professionnelle, spécialisée dans l'enregistrement et le traitement des voix.

L'objectif n'est pas de multiplier les fonctions pour impressionner visuellement, mais de développer un logiciel réellement utilisable dans un studio, beau à voir, avec des couleurs mélangées comme par un vrai artiste.

- Cubase Pro guide l'architecture, l'édition, le mixage, l'inspecteur, les menus et le routage.
- Fender Studio Pro 8 guide l'ergonomie, la navigation et la fluidité.
- Logic Pro guide le ralentissement du projet, les couleurs et l'assistant mastering.
- Melodyne, RePitch, VariAudio, Flex Pitch, Auto-Tune et Vocalign guident la justesse et l'alignement.
- Nectar, StudioVerse et VocalChain guident la chaîne vocale en un plugin.
- Les plugins de référence guident la conception fonctionnelle et sonore de chaque famille, sans copie de code ni de ressources propriétaires.
- Chaque plugin natif fonctionne dans DOC ART STUDIO et, en plugin indépendant VST3 et AU, dans les autres logiciels compatibles.
- Les assistants proposent, Doc valide, tout reste modifiable.
- Français par défaut, puis anglais, lingala et swahili.
- Aucun bouton fictif, aucune mesure inventée, aucune fonction terminée sans codage, compilation, tests et validation sur la vraie voix de Doc quand la voix est concernée.

DOC ART STUDIO doit être un véritable outil de production audio professionnel, à l'image de Doc : la voix au centre, l'art dans les couleurs, et la preuve à chaque étape.

## Décisions du 17 décembre 2026 au soir

- **Analyzer** : nom en anglais confirmé par Doc.
- **Export** : choix **MP3 ou WAV** à l'export, confirmé par Doc.
