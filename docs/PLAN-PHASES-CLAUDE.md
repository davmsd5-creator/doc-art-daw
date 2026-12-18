# DOC ART STUDIO — Plan en phases pour Claude

Mis à jour le 17 décembre 2026 au soir, aligné sur `CAHIER-DES-CHARGES-COMPLET.md`, section 32.
En cas de contradiction, le cahier des charges complet fait foi. Ne pas utiliser un ancien découpage.

## Comment on avance

- Une session Claude = une phase, ou un seul processeur dans les phases qui en contiennent plusieurs.
- Première session : phase 0 uniquement, audit différentiel, aucun code nouveau.
- Ensuite, priorité à la base utilisable : phases 1 à 5, avec la correction de l'écoute en direct de l'éditeur de justesse (phase 11) possible dès le début si Doc le choisit, car elle est légère et retestable tout de suite.
- Chaque phase se termine par compilation, tests automatisés avec nombres exacts, compte rendu simple, puis arrêt. Doc montre le compte rendu à Muse avant la phase suivante.
- Prévenir Doc avant tout gros chantier consommateur : il veut ménager ses limites.

## Modèle et effort selon le travail

| Travail | Modèle et effort |
|---|---|
| Audit, architecture, moteur temps réel, DSP sensible, revue finale | **Opus + Élevé** |
| Implémentation d'un morceau bien défini | **Opus + Moyen** |
| Interface, Browser, presets, documentation, correction simple | **Sonnet + Moyen** |
| Exploration du code par un sous-agent | **Haiku + Faible ou Moyen** |
| Bug très difficile après échec en Élevé | **Opus + Extra**, ponctuellement |
| Travail courant | **Jamais Max** |

Règle d'équipe : un seul agent écrit le code à la fois. Les autres agents restent en lecture seule pour explorer, relire ou préparer des tests. Maximum trois agents, avec des zones de fichiers séparées.

## Phase 0 — Base saine et audit différentiel

**Modèle : Opus + Élevé pour l'audit ; Sonnet + Moyen pour la documentation.**


- Comparer ce cahier complet au code réel, section par section.
- Classer chaque fonction : VALIDÉE, À AMÉLIORER, À CORRIGER, À DÉVELOPPER, À VÉRIFIER.
- État Git, branche `studio-voix`, commits et patchs locaux étape 9 et Bibliothèque.
- Compilation et nombre exact de tests réussis.
- Liste des contradictions et décisions à trancher, section 34.
- Base sauvegardée, aucune fonction existante supprimée.

État : étape 0 déjà terminée le 17 décembre 2026, release étape 8 publiée, 554 tests sur 554. À refaire seulement en audit différentiel contre ce cahier fusionné.

## Phase 1 — Étape 9 moteur : valider et publier

**Modèle : Opus + Élevé.**


- Étape 9 déjà terminée en local, 574 tests sur 574 : ne pas la refaire.
- La valider sur la vraie carte son de Doc en multipiste.
- La publier dès que la voie de publication GitHub est débloquée, sans redemander à Doc une autorisation déjà répétée.
- Après tout envoi touchant `build.yml`, attendre la fin de fabrication avant tout autre envoi, suivre la fabrication jusqu'à la release et vérifier le rapport Apple Silicon.

## Phase 2 — Fondations : projet vide, enregistrement, édition de base

**Modèle : Opus + Élevé pour les fondations et le moteur ; Opus + Moyen pour le code bien défini ; Sonnet + Moyen pour l'interface.**


- Projet neuf totalement vide vérifié, modèles uniquement sur demande.
- Format `.docart`, compatibilité anciens projets, migrations contrôlées.
- Autosave, récupération, fichiers manquants, intégrité des médias.
- Transport réel, lecture, enregistrement multipiste, monitoring, entrées et sorties.
- Buffers, fréquences, latence mesurée et affichée.
- Corrections de test : hauteur des pistes, prises en boucle sans pistes automatiques ni déplacements liés, coupe automatique des silences avec validation.
- Interface : barre de menus complète, barre d'outils, règle mesures / secondes / échantillons / timecode, inspecteur, couleurs piste et morceau, menus clic droit, bloc-notes paroles.

Porte de sortie : projet vide vérifié, ancien projet rouvert, enregistrement et lecture testés, récupération testée, régression réussie.

## Phase 3 — Édition, prises et montage

**Modèle : Opus + Élevé pour l'architecture d'édition ; Opus + Moyen pour l'implémentation.**


- Import, déplacement, découpe, duplication, copie, collage, fondus, édition non destructive.
- Boîte à outils complète avec raccourcis.
- Formes d'onde réelles, annuler et rétablir fiables.
- Voies de prises : conservation, écoute, comparaison, sélection, renommage, descente manuelle vers piste indépendante.
- Montage des meilleures parties par segments, transitions, limites ajustables, prévisualisation.
- Rendu de piste propre, gel et dégel.
- Ralentir le projet pour chanter, hauteur conservée.
- Prises originales toujours accessibles.

## Phase 4 — Console, routage, groupes et automation

**Modèle : Opus + Élevé pour la console, le routage et l'automation ; Opus + Moyen pour le code ; Sonnet + Moyen pour l'interface.**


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

## Phase 5 — Bibliothèque : presets, collections, chaînes, Browser

**Modèle : Sonnet + Moyen ; Opus + Moyen seulement pour l'intégration moteur.**


Déjà terminée en local, 596 tests sur 596 : valider contre ce cahier, compléter, ne pas reconstruire.

- Catégories par familles et par rôles vocaux.
- Création, renommage, duplication, suppression, favoris, recherche, import, export.
- Collections personnelles, versions de presets, compatibilité anciens réglages.
- Chaînes vocales éditables, chaînes d'usine par style et rôle, jamais créées automatiquement dans une session vide.
- Browser et Média : audio, beats, plugins, presets, chaînes, références, projets récents, préécoute réelle.

Porte de sortie : presets personnels jamais écrasés silencieusement, import et export testés, préécoute fonctionnelle.

## Phase 6 — Dynamique, limiteurs, gate, de-esser, résonances, parallèles

**Modèle : Opus + Élevé pour l'architecture DSP et la revue ; Opus + Moyen pour chaque processeur, un par session.**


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

## Phase 7 — Multibande

**Modèle : Opus + Élevé pour la conception ; Opus + Moyen pour chaque processeur.**


- Doc C4, Doc C6, MB Pro.
- Bandes réglables, crossovers, compression et expansion par bande, solo et bypass des bandes, sidechain par bande.
- Égaliseur dynamique, saturation multibande, de-esser multibande à étudier.
- Affichage fidèle au traitement réel.

## Phase 8 — Égaliseurs et couleur

**Modèle : Opus + Élevé pour la conception DSP ; Opus + Moyen pour chaque processeur ; Sonnet + Moyen pour l'interface.**


- EQ Pro D 4 : analyseur temps réel avant et après, fréquences dominantes, bandes dynamiques, suivi de hauteur de la voix, option Match.
- EQ 31 bandes.
- Pultec, API, Neve, SSL analogiques. Référence « Mag EQ » à préciser avant implémentation.
- Retrait de l'égaliseur générique anglais du parcours, anciennes sessions ouvrables.
- Saturations : Decapi, Sat, Black HG-2, Satu, Doc 37, VSM-3.
- Tranches de console : SSL E, SSL G, Neve, API Vision, Omni Doc.
- Préamplis à caractères distincts.

Porte de sortie : courbe affichée conforme à la réponse mesurée, bypass propre, automation et presets testés, refonte visuelle au niveau des références.

## Phase 9 — Tempo central, reverb et delay, stéréo

**Modèle : Opus + Élevé pour le tempo central ; Opus + Moyen pour chaque effet.**


- Tempo de session, Tap Tempo, synchronisation.
- Reverbs Vintage Verb, R Pro D, Lexi Doc, D-Reverb, Alti-D Verb : Room, Hall, Plate, Spring, Cathedral, Ambience, courte, longue, créative, environ 120 presets.
- Delays Echo Sexy, Doc Delay, DAVless, Doc Halla Delay, Lexicon : simple, stéréo, ping-pong, slapback, court, long, synchronisé, créatif, modulation, filtres.
- Imageurs D1, Imager, Stéréo, Docteur, Wider, Stéréo 1 : largeur par bandes, rotation, asymétrie, contrôle mono, visualisation.

Porte de sortie : changement de tempo sans artefact majeur, queues de reverb et delay correctes, presets et automation sauvegardés.

## Phase 10 — Voix : nettoyage, chaîne vocale, assistants voix

**Modèle : Opus + Élevé.**


- Clean Doc, De-Plosive, De-Click, De-Reverb, Vocal Ride, Doubleur.
- Chaîne vocale en un plugin : assistant, chaînes d'usine par style et rôle, simplicité, validation.
- Voice Assistant complet.
- Étudier cette voix : analyse d'une voix mixée isolée, proposition de chaîne, inserts, envois et automation, validation.

## Phase 11 — Justesse et alignement

**Modèle : Opus + Élevé. Extra seulement pour un bug d'algorithme de hauteur persistant après échec en Élevé.**


- Détection classique sans IA : hauteur, notes, tonalité proposée jamais imposée.
- Modes Simple, Avancé, Graphique, Live.
- **Écoute en direct pendant le déplacement d'une note**, lecture reflétant les corrections avant application, comparaison avec l'original. Correction prioritaire, possible dès le début si Doc le choisit.
- Vitesse de correction, humanisation, tolérance, formant, vibrato, transitions, hard tune.
- Alignement des doubles et chœurs.
- Presets de justesse éditables.
- Latence réelle mesurée.

Porte de sortie : tests sur signaux synthétiques et vraie voix de Doc, latence connue, aucun paramètre décoratif.

## Phase 12 — Mic Mod

**Modèle : Opus + Élevé.**


- N'importe quel micro source, profils source et cible, signatures Sony C-800G, Neumann, Universal Audio à étudier.
- Adaptation fréquentielle, caractère tonal, proximité si possible, intensité, niveau.
- Comparaison à niveau compensé, aucune promesse de reproduction parfaite.
- Validation sur vraies voix et vrai micro de Doc.

## Phase 13 — Mesure, référence, mastering, export

**Modèle : Opus + Élevé pour les mesures, la référence et le mastering ; Opus + Moyen pour l'export ; Sonnet + Moyen pour l'interface.**


- Analyzer à modules combinables épinglable, mesures calibrées.
- Reference à niveau égalisé, plusieurs références organisées.
- Mastering Assistant très avancé, styles dont afrobeat, avant et après à volume égal, validation.
- Contrôle final LUFS, True Peak, dynamique, spectre, stéréo, phase.
- Export **MP3 ou WAV au choix de Doc** (confirmé le 17 décembre 2026 au soir), AIFF, FLAC, mix, pistes, groupes, régions, progression, erreurs, rapport, fichier relu et mesuré.

Porte de sortie : mesures calibrées sur signaux connus, unités et temps d'intégration affichés, aucune valeur fictive, aucune conversion annoncée sans être réelle.

## Phase 14 — Langues, thèmes et finition d'interface

**Modèle : Sonnet + Moyen ; Opus + Moyen pour l'intégration.**


À préparer dès le départ dans l'architecture, à livrer progressivement :

- français par défaut complet ;
- anglais complet et relu ;
- lingala et swahili préparés puis relus par une personne qui parle la langue ;
- autres langues internationales ensuite ;
- thèmes du logiciel, 10 couleurs numérotées par plugin, couleurs pistes et morceaux ;
- direction artistique finale : beau à voir, couleurs comme un vrai artiste, aucun rendu générique.

## Phase 15 — Plugins indépendants VST3 et AU

**Modèle : Opus + Élevé pour l'architecture ; Opus + Moyen pour chaque plugin.**


Ordre obligatoire :

1. Séparer le cœur de traitement partagé des adaptateurs logiciel, VST3 et AU.
2. Choisir un plugin pilote, par exemple un compresseur ou un EQ.
3. Compiler le pilote en VST3 macOS et Windows, AU macOS.
4. Tester dans des logiciels externes compatibles, dont Cubase et Logic Pro lorsque disponibles.
5. Étendre aux autres familles, une par une.
6. Installation standard, détection par les scanners, versions, désinstallation propre.

Porte de sortie : un plugin n'est déclaré compatible que s'il a réellement fonctionné dans un hôte externe.

## Phase 16 — Durcissement, Mac et Windows, distribution

**Modèle : Opus + Élevé pour l'audit final ; Sonnet + Moyen pour les corrections simples.**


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
