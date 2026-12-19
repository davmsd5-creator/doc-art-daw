## Égaliseurs

Cette version est la plus récente. Elle apporte la famille Égaliseurs : 6 égaliseurs dans le menu des effets, catégorie **EQ**.

### Ce qui est nouveau
- **EQ Pro D 4** : remplace l'ancien « EQ ». Tes anciens projets s'ouvrent avec les mêmes réglages et le même son. Analyseur de spectre avant / après derrière la courbe, fréquences qui ressortent repérées (un clic dessus les baisse), coupe-bas et coupe-haut, 6 bandes en cloche, encoche ou inclinaison, Stéréo / Mid / Side, écoute d'une bande seule (touche S), bandes dynamiques (touche D), bandes qui suivent la note chantée (touche T), niveau compensé pour comparer A/B au même volume.
- **Match** (dans EQ Pro D 4) : choisis un morceau de référence, laisse jouer ta piste quelques secondes ; une courbe en pointillés est proposée. **Appliquer** ou **Annuler** ; un seul Ctrl+Z la défait.
- **EQ 31 bandes** : 31 curseurs ; glisse la souris en travers pour dessiner la courbe, double-clic = 0 dB, plage ± 6 ou ± 12 dB, 11 presets.
- **Pultec** : graves montés et baissés en même temps (creux juste au-dessus), aigus larges ou serrés, chaleur de lampe.
- **API** : la cloche se resserre quand on pousse, punch de l'ampli.
- **Neve** : graves plus denses, petit creux musical au-dessus du grave, coupe-bas.
- **SSL** : égaliseur de console, précis au dixième de dB, propre tant que CONSOLE est à 0 (ce n'est pas le SSL Bus de la Dynamique).
- **Fenêtre** : même fenêtre que la Dynamique (A/B, thèmes, Afficher 50 à 200 %, épingle). Glisser une poignée = fréquence et niveau, molette = largeur, double-clic = allumer / éteindre, clic droit = forme. 69 presets d'usine en anglais.
- Pas encore : lien avec Soothe1, phase linéaire, suréchantillonnage dans la couleur analogique. Match propose au plus 2 plateaux et 4 cloches.

### Vérifié par les tests
- **917 tests automatiques réussis, 0 échec**, dont 23 pour la famille Égaliseurs.
- Mesuré : la courbe de l'écran colle au son (0,08 dB au plus), Mid / Side exact (-12,00 dB d'un côté, 0,00 dB de l'autre), bande dynamique (-9,00 dB sur un son fort, 0,00 dB sur un son faible), suivi de la voix (330 Hz repérés à 330,1 Hz), Match à 0,23 dB de la référence, chaque égaliseur a son propre caractère (Pultec harmoniques paires, API impaires, Neve plus dense dans les graves, SSL le plus propre).

### À vérifier sur ton Mac
1. Ouvre un ancien projet qui avait « EQ » : il s'appelle maintenant **EQ Pro D 4** et sonne pareil.
2. Sur une voix : glisse une poignée, puis touche **S** pour écouter la bande seule.
3. **Match** : choisis un morceau, joue ta piste 3 secondes, regarde les pointillés, puis **Appliquer**.
4. Essaie **Pultec**, **API**, **Neve** et **SSL** sur la même voix, en poussant leur bouton de couleur.
5. **EQ 31 bandes** : glisse la souris en travers des curseurs.
6. Afficher 150 %, ferme, rouvre : toujours 150 %. **Rien de cassé** : prises, export, console, routage, Dynamique, Multibande.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
