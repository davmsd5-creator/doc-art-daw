## DOC ART STUDIO V6 - étape 4 : l'automatisation (volume, panoramique, effets ; Touch, Latch, Écriture)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### Les couloirs d'automation, sous chaque piste
- Le bouton **A** d'une piste (ou la touche **A**, ou Projet > Afficher l'automation de la piste) ouvre ses couloirs sous elle. Un petit point sous le A veut dire que la piste a des courbes cachées.
- Une courbe par couloir : **Volume**, **Panoramique**, ou **n'importe quel réglage d'un effet de la piste** (les 10 effets DOC ART, DOC ART Voix, Justesse, Nettoyage, les effets du moteur, et tes plugins VST3 / AU). Le menu du couloir range les réglages par effet ; **+** ajoute un couloir, **×** le masque (la courbe reste jouée).
- Sur la courbe : **clic** = un point, **glisser** = le déplacer (calé sur la grille ; Cmd/Ctrl pour s'en libérer), **double-clic** = le supprimer, **clic droit** = taper la valeur exacte (en dB pour le volume), ajouter un point, effacer la courbe. Le point survolé montre sa valeur et sa position (mesure, temps).
- Le haut et le bas du couloir sont écrits à droite (+6 dB / -inf, D / G...), la valeur du moment est affichée à gauche.

### Les modes, piste par piste (comme dans les studios pro)
- **Lecture** : la courbe est jouée, rien ne s'écrit.
- **Touch** : pendant la lecture, la courbe s'écrit tant que tu tiens le fader ou le bouton ; quand tu lâches, la courbe d'avant revient en douceur (50 ms).
- **Latch** : la courbe s'écrit dès que tu touches un réglage, et continue avec la dernière valeur jusqu'à l'arrêt.
- **Écriture** : dès le départ de la lecture, les courbes de la piste sont réécrites ; quand tu lâches, la piste passe en Latch pour ne pas tout effacer au passage suivant.
- Les faders et panoramiques de la console, et les boutons des fenêtres des effets DOC ART, écrivent pendant la lecture. Un passage écrit s'annule d'un seul **Cmd+Z**.
- **Projet > Lire l'automation** coupe ou remet toutes les courbes d'un coup (rien n'est effacé).

### Le son
Le volume, le panoramique et les réglages suivent les courbes sans clic, à la lecture comme à l'export. Les courbes, les couloirs affichés et le mode de chaque piste sont enregistrés dans le projet.

### Tests
481 tests automatiques, dont 22 pour l'automatisation : points posés, glissés et supprimés à la souris, rendu qui baisse de 20,00 dB exactement sur la courbe et sans clic, panoramique de gauche à droite, sortie de DOC ART EQ automatisée (12,00 dB), projet rouvert avec ses couloirs et ses courbes, Touch (retour à la courbe d'avant), Latch, Écriture (puis Latch), Lecture (rien ne s'écrit), fader de la console et bouton de DOC ART EQ qui écrivent.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
