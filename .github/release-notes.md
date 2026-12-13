## DOC ART STUDIO V6 - étape 8 : l'export pro (groupes, retours d'effet, WAV / AIFF / FLAC, 96 kHz, rapport)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### Exporter séparément les groupes et les effets
- Dans la fenêtre **Exporter** (Cmd+E), la liste « Séparément » montre maintenant les pistes, **les groupes** (par exemple « Bus Voix (groupe) » : toutes les voix qui y sortent, passées par ses effets et son volume) et **les retours d'effet** (« Reverb (retour d'effet) » : seulement le son de la réverbe, sans le son direct des voix).
- **Tout** coche tout d'un clic (export multipiste), **Aucune** décoche tout. Tous les fichiers commencent au même instant.

### Le mix pour le mastering
- Le mix peut sortir **sans les effets du Master** (DOC ART Master, limiteur...) : c'est ce qu'on envoie à un ingénieur de mastering. Le volume du Master reste.

### Formats et zones
- **WAV, AIFF ou FLAC** (le FLAC est deux fois plus léger, sans perte), en **16 bits** (avec dither), **24 bits** ou **32 bits flottant** (WAV), à **44,1, 48, 88,2 ou 96 kHz**.
- Nouvelle zone : **d'un repère au suivant** (ou du dernier repère à la fin du morceau).

### Ranger et vérifier
- Option **dossier à part** : chaque export dans son propre dossier « Ma chanson - 2026-12-13 22h40 ».
- Après l'export, chaque fichier est **mesuré** (LUFS, crête vraie) : le résultat du mix s'affiche, et un **Rapport d'export.txt** est écrit à côté des fichiers (réglages, zone, format, ce que contient chaque fichier, ses niveaux, et un avertissement si ça risque de saturer).

### Tests
554 tests automatiques, dont 27 pour cette étape : piste, groupe et retour d'effet exportés seuls (le bon son, au bon niveau, sans le son direct pour l'effet), les mêmes en « sèches », la session jamais modifiée, AIFF, FLAC et WAV 96 kHz (vrai rendu à 96 kHz, même son dans les trois formats), mix sans les effets du Master (-12 dB d'écart mesuré), export entre deux repères (1,5 s), dossier à part, mesure du mix et rapport, fenêtre Exporter.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
