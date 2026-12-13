# DOC ART STUDIO - le studio voix

Un logiciel de studio pensé pour la voix, inspiré de Cubase Pro : on importe son beat, on enregistre sa voix,
on choisit ses meilleures prises, on mixe et on exporte. Pas de MIDI ni d'instruments pour l'instant : tout est fait pour l'audio et le chant.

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
7. **Exporter** *(terminée)* : fenêtre « Exporter » (Cmd+E) : le mix (comme on l'entend) et les pistes séparées (avec leurs effets ou sèches, même celles qui vont dans un groupe ou qui sont coupées), sur tout le morceau, la boucle ou une section ; WAV 16, 24 ou 32 bits flottant, 44,1 ou 48 kHz ; mix normalisé à -1 dB ; jamais d'écrasement (« Lead 2.wav »...). La session ouverte n'est jamais modifiée.

**V2 - Polir**, en 3 étapes :

1. **La chaîne voix** *(terminée)* : l'effet « DOC ART Voix », dans les effets intégrés de la console : coupe-bas, égaliseur (boue, présence, air), de-esser (baisse les « s » seulement quand ils dépassent, quel que soit le volume), compresseur (seuil, ratio, attaque, relâchement, gain automatique), chaleur (saturation) et sortie, avec vumètres de réduction et des réglages tout prêts (Lead afro, Lead douce, Rap, Chœurs, Ad-libs, Neutre).
2. **La justesse en direct** *(terminée)* : l'effet « DOC ART Justesse », façon Auto-Tune : la voix est ramenée sur la note la plus proche de la gamme de la session (ou d'une gamme choisie : majeure, mineure, chromatique), avec la vitesse (0 ms = effet robot) et l'intensité ; la note chantée et la correction s'affichent en direct. Retard d'environ 20 ms.
3. **Mes réglages** *(terminée)* : dans la fenêtre de « DOC ART Voix » et de « DOC ART Justesse », le menu des réglages : « Enregistrer mes réglages... » sous un nom, les retrouver dans toutes les sessions, en supprimer.

**V3 - Accorder**, en 3 étapes :

1. **Voir et corriger les notes** *(terminée)* : la fenêtre « Accorder » (double-clic sur un clip de voix, Alt+A, ou clic droit > Accorder la prise) façon VariAudio : la prise est analysée et montrée en notes sur une grille de piano, avec la hauteur chantée et la hauteur corrigée ; glisser une note (au demi-ton, ou au cent avec Alt), flèches haut / bas, double-clic : sur la gamme, « Caler sur la gamme » (avec l'intensité), « Lisser le vibrato », « Écouter », « Appliquer à la prise » (une version accordée est fabriquée, le fichier d'origine n'est jamais touché, Cmd+Z pour revenir) et « Prise d'origine ». Les corrections restent dans la session : on les reprend quand on veut.
2. **Retoucher les notes** *(terminée)* : couper une note (Alt + clic, ou « Couper » au curseur), recoller des notes (G), déplacer le début et la fin d'une note par ses bords, le volume de chaque note (-24 à +12 dB), des transitions nettes ou glissées entre les notes (5 à 200 ms), et un nouveau moteur de rendu (PSOLA, période par période) qui garde le timbre de la voix même quand une note est montée ou descendue de plusieurs demi-tons.
3. **Harmonies et MIDI** *(terminée)* : dans « Accorder », « Harmonie... » crée une voix à la tierce, à la quinte ou à l'octave (au-dessus ou en dessous), dans la gamme de la session, sur une nouvelle piste juste sous la voix (à -4 dB, même sortie) ; le clip d'harmonie se retouche ensuite note par note ; « MIDI... » enregistre les notes dans un fichier MIDI au tempo de la session (pour FL Studio ou Cubase).

**V4 - Aligner et nettoyer**, en 3 étapes :

1. **Aligner les doublures** *(terminée)* : clic droit sur un clip > « Aligner sur une autre piste » (ou Alt+L pour le lead), façon VocAlign : les clips choisis (doublures, chœurs, backs) sont comparés au lead toutes les 10 ms, puis chaque passage avance ou recule pour tomber en même temps que lui (jusqu'à ±300 ms), sans changer de hauteur ni de timbre ; force 100 %, 70 % ou 50 % ; le fichier d'origine n'est jamais touché, « Annuler l'alignement » pour revenir.
2. **Les respirations** *(terminée)* : clic droit sur un clip > Respirations (ou Alt+B pour -12 dB) : les respirations sont trouvées toutes seules (un souffle assez fort, large et doux, entre les notes ; pas les « s » ni le bruit de fond), puis chacune devient un petit clip « respiration » baissé de 6, 12 ou 18 dB, ou presque coupé, avec des fondus de 5 ms ; elles restent choisies pour régler leur volume à la main ; Cmd+Z pour tout remettre.
3. **Le bruit** *(terminée)* : l'effet « DOC ART Nettoyage » (console, effets intégrés) : réduction du bruit de fond en direct (le bruit est appris tout seul, en continu : souffle, ventilateur, ronflement ; réduction et seuil), et une porte pour le silence entre les phrases (profondeur, seuil, relâchement) ; réglages tout prêts (Léger, Moyen, Fort, Chambre avec ventilateur, Porte seule) ; retard de 46 ms compensé à la lecture.

**V5 - Outils intelligents**, en 3 étapes :

1. **Le tempo et la tonalité du beat** *(terminée)* : à l'import du beat (ou Projet > Trouver le tempo et la tonalité du beat), le studio écoute le beat et trouve son tempo (BPM) et sa tonalité (par exemple La mineur), puis propose de régler la session comme lui : la grille, le métronome, le delay, et la gamme d'Accorder et de DOC ART Justesse (« Oui », « Seulement le tempo » ou « Non » ; Cmd+Z pour revenir). Un tempo écrit dans le nom du fichier (« 98 BPM ») passe en premier. La tonalité n'est proposée que si elle est nette (pas sur une batterie seule).
2. **Le mix des voix proposé** *(terminée)* : Projet > Proposer un mix des voix : chaque piste de voix est écoutée (son niveau quand elle chante, son bruit de fond dans les silences) et réglée par rapport au beat : le lead 2 dB sous le beat, la doublure 6 dB sous le lead, les backs 8 dB, les chœurs 9 dB, les ad-libs 4 dB ; doublures, backs, chœurs et ad-libs écartés à gauche et à droite ; DOC ART Voix avec le réglage du rôle (Lead douce si le beat est lent, Lead afro sinon, Chœurs, Ad-libs) ; DOC ART Nettoyage quand le bruit de fond s'entend ; plus de reverb sur les chœurs, plus de delay sur les ad-libs. La fenêtre explique chaque choix, voix par voix ; rien ne change avant « Appliquer ce mix », et Cmd+Z remet tout.
3. **Le master pour le streaming** *(terminée)* : Projet > Préparer le master pour le streaming : le morceau est rendu, mesuré comme le font les plateformes (loudness en LUFS selon la norme ITU-R BS.1770, crête réelle en dBTP, plage de loudness), puis l'effet « DOC ART Master » (gain, coupe-bas, grave, air, colle, limiteur à crête réelle) est réglé tout seul pour -14 LUFS avec une crête réelle sous -1 dBTP ; le résultat est vérifié sur un vrai rendu, chaque chiffre est expliqué comme dans une formation, et « Exporter le master » le sort en WAV 24 bits, 44,1 kHz. Dans la console, DOC ART Master montre la loudness en direct (momentanée, court terme, intégrée) ; Cmd+Z pour tout remettre.

**V6 - Studio pro** (audit de départ : [docs/AUDIT-V5.md](docs/AUDIT-V5.md)), en 10 étapes :

1. **L'architecture des effets et DOC ART EQ** *(terminée)* : tous les nouveaux effets DOC ART partagent la même base (paramètres automatisables enregistrés dans le projet, réglages d'usine et « mes réglages », contournement ACTIF / CONTOURNÉ, Entrée et Sortie avec vumètres, réglages qui glissent sans clic) et la même fenêtre ; le menu des effets intégrés est rangé par catégorie. **DOC ART EQ** : 8 bandes (coupe-bas et coupe-haut de 6 à 48 dB/oct, grave et aigu en plateau ou en cloche, 4 cloches), poignées à glisser sur la courbe, analyseur de spectre avant ou après l'EQ.
2. **La dynamique** *(terminée)* : **DOC ART Compresseur** (seuil, ratio, genou, attaque, relâchement fixe ou automatique, détection crête ou RMS, coupe-bas du détecteur, compensation automatique, mélange pour la compression parallèle), **DOC ART Gate** (gate ou expander, profondeur, hystérésis, maintien, filtres du détecteur), **DOC ART De-Esser** (détection relative qui suit la voix ou absolue, baisse des aigus seulement ou de tout le signal, écoute des « s »), **DOC ART Transient** (attaque et maintien, sans seuil), **DOC ART Limiteur** (crête réelle, 2 ms d'avance, gain de maximiseur, loudness de sortie). Chacun avec sa courbe entrée / sortie et l'historique de la réduction.
3. **L'espace et la couleur** *(terminée)* : **DOC ART Reverb** (6 espaces : pièce, studio, salle, plaque, cathédrale, ambiance ; taille, durée, pré-délai, réflexions, amortissement, filtres, modulation, largeur), **DOC ART Delay** (calé sur le tempo de 1/32 à 1 mesure, triolets et pointées, ou en millisecondes ; stéréo, ping-pong, mono ; filtres, effet bande, saturation des échos, ducking), **DOC ART Saturation** (bande, lampe, transistor, doux ; suréchantillonnée 4 fois ; exciter ; volume constant), **DOC ART Stéréo** (largeur des graves, médiums et aigus, graves en mono, balance, goniomètre et corrélation de phase).
4. **L'automatisation** *(terminée)* : le bouton **A** d'une piste (ou la touche A) ouvre ses couloirs d'automation sous elle : **volume**, **panoramique** et **n'importe quel réglage d'un effet** de la piste (effets DOC ART, effets du moteur, VST3, AU), un couloir par courbe (+ pour en ajouter, × pour le masquer). Sur la courbe : clic = un point, glisser = le déplacer (calé sur la grille, Cmd/Ctrl pour s'en libérer), double-clic = le supprimer, clic droit = taper la valeur, effacer la courbe. Chaque piste a son **mode** : **Lecture** (la courbe est jouée), **Touch** (on écrit tant qu'on tient le fader ou le bouton, puis la courbe d'avant revient en douceur), **Latch** (on écrit dès qu'on touche, jusqu'à l'arrêt), **Écriture** (on réécrit dès le départ ; ensuite la piste passe en Latch). Faders et panoramiques de la console et boutons des fenêtres d'effets écrivent pendant la lecture ; un passage écrit s'annule d'un seul Cmd+Z. Projet > Lire l'automation coupe ou remet toutes les courbes. Le son suit les courbes sans clic, dans la lecture comme dans l'export, et tout est enregistré dans le projet.
5. **Prises et édition** *(terminée)* : **vrais fondus enchaînés** à chaque raccord entre deux prises du montage (le passage d'avant baisse pendant que le suivant monte, à puissance constante : plus de petit creux ; 10 ms par défaut, réglable de 5 à 80 ms dans le menu de la piste) ; **récupérer une prise supprimée** (clic droit sur la piste, même après avoir fermé et rouvert le projet) ; **repères** : M (ou Inser) en pose un à la tête de lecture, Maj+N / Maj+B vont au suivant / au précédent, dans la règle on clique dessus pour y aller, on le glisse, double-clic pour le renommer, clic droit pour le menu, et Transport > Aller au repère ; **décalage fin** des clips sélectionnés : Cmd+flèches = 10 ms, Cmd+Maj+flèches = un pas de grille ; **raccourcis clavier personnalisables** (Studio > Raccourcis clavier..., en français, gardés pour la prochaine fois, « Revenir aux touches d'origine »).
6. **Plugins externes** *(terminée)* : tes plugins VST3 / AU rangés **par catégorie** (EQ, Dynamique, Espace, Couleur, Stéréo, Voix, Restauration, Master, Modulation, Outils) et **par marque** dans le menu des effets ; **chaînes d'effets** : les effets d'une piste (DOC ART, VST3, AU, avec leurs réglages) enregistrés sous un nom et rechargés sur n'importe quelle piste de n'importe quel projet, en remplaçant ou à la suite (clic sur une case d'effet > Chaînes d'effets) ; **réglages des plugins VST3 / AU** : enregistrer et recharger tout leur état, leurs réglages d'usine, les fichiers .vstpreset ; **plugins introuvables** à l'ouverture d'un projet (fait sur un autre ordinateur) : signalés, montrés en rouge dans la console, le son passe, leurs réglages restent dans le projet et ils reviennent tout seuls après une recherche de plugins.
7. **Projet** *(à venir)* : sauvegarde automatique, récupération après incident, historique, fichiers manquants.
8. **Export pro** *(à venir)* : groupes et bus, formats, fréquences, dither.
9. **Moteur** *(à venir)* : charge processeur, décrochages, test de charge.
10. **Les effets DOC ART en VST3 / AU** *(à venir)* : pour les utiliser dans d'autres logiciels.

## Fabriquer soi-même

```
git clone --recursive https://github.com/davmsd5-creator/doc-art-daw.git
cd doc-art-daw
git checkout studio-voix
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target DocArtStudio --parallel
```

GitHub le fait tout seul à chaque envoi de code (onglet **Actions**).

Le nom de la page de l'étape en cours est dans `.github/etape.env`, et son texte dans `.github/release-notes.md`.
À chaque nouvelle étape, on change ces deux fichiers, jamais `.github/workflows/build.yml` : GitHub refuse
de créer la page d'une version qui modifie ce fichier quand une version plus récente a été envoyée pendant sa fabrication.
