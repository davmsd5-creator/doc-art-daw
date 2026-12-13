## DOC ART STUDIO V6 - étape 2 : la dynamique (compresseur, gate, de-esser, transient, limiteur)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### 5 nouveaux effets DOC ART (Console > case d'effet > Effets intégrés > Dynamique)
- **DOC ART Compresseur** : seuil, ratio, genou, attaque, relâchement (fixe, ou **automatique** : court après un coup isolé, long quand ça compresse sans arrêt), détection **crête** ou **RMS**, coupe-bas du détecteur (pour que les basses ne fassent pas pomper), **compensation automatique**, **mélange** (compression parallèle, façon « New York »). Réglages d'usine : Voix naturelle, Voix devant (rap, afro), Voix douce (kizomba, zouk), Bus voix : colle, Parallèle (New York), Beat : punch.
- **DOC ART Gate** : **gate** (coupe franche) ou **expander** (en douceur), profondeur, hystérésis (pas de claquements quand le son hésite autour du seuil), attaque, **maintien**, relâchement, filtres du détecteur. Pour enlever le bruit entre les phrases.
- **DOC ART De-Esser** : baisse les « s », « ch » et « t » seulement quand ils dépassent. Détection **relative** (le seuil suit le volume de la voix) ou absolue ; baisse **les aigus seulement** (le reste de la voix n'est pas touché) ou tout le signal ; **ÉCOUTER LES S** pour trouver la bonne fréquence.
- **DOC ART Transient** : plus ou moins d'**attaque** (le claquant du début) et de **maintien** (la queue du son), sans seuil, rapide / moyen / doux, écrêtage doux, mélange.
- **DOC ART Limiteur** : limiteur / maximiseur à **crête réelle** (le même que DOC ART Master), Gain pour pousser le son, plafond, relâchement, loudness de sortie affichée.

Chaque fenêtre montre la **courbe entrée / sortie** (avec le niveau qui arrive) et l'**historique** des 4 dernières secondes. Tout est automatisable, enregistré dans le projet, avec réglages d'usine et « mes réglages ».

### Toujours là (étape 1)
- **DOC ART EQ** : 8 bandes, coupe-bas / coupe-haut jusqu'à 48 dB/oct, analyseur de spectre.
- La même fenêtre pour tous : Réglages, ACTIF / CONTOURNÉ, Entrée et Sortie avec vumètres.

### Tests
452 tests automatiques, dont les mesures de chaque effet (niveaux, temps, « s » baissés de 6 dB sans toucher la voix, crête réelle sous le plafond), 91 réglages au hasard sans aucun son qui part à l'infini, et chaque effet au moins 300 fois plus rapide que le temps réel.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
