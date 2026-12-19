## Multibande

Cette version est la plus récente. Elle apporte la famille Multibande : le son est partagé en bandes (graves, médiums, aigus...) et chaque bande est traitée à part.

### Ce qui est nouveau
- **Doc C4** : compresseur 4 bandes. Chaque bande a son seuil et sa plage (négative = baisse quand ça dépasse, positive = remonte), attaque, relâchement, gain, solo et bypass.
- **Doc C6** : la même chose en 6 bandes, avec en plus un **sidechain par bande** : une bande peut écouter une autre piste (par exemple les graves de la basse qui se poussent sous le kick).
- **MB Pro** : de 2 à 6 bandes ; chaque bande compresse, ou baisse le son faible (souffle, résonance de pièce). Ratio, plage, avance 0, 2 ou 5 ms.
- **Maxim multibande** : nouveau réglage BANDES (Large, 2, 3, 4). En multibande, les graves ne font plus pomper les aigus. Par défaut Large : tes anciens projets sonnent comme avant.
- Aussi : **Égaliseur dynamique** (4 bandes qui ne bougent que quand la fréquence dépasse) et **Saturation multibande** (chaleur par zones, les graves restent propres).
- **Fenêtre** : même fenêtre que la Dynamique (A/B, thèmes, Afficher 50 à 200 %, épingle). Sur l'écran : clic sur une bande pour la choisir, glisser haut / bas = son gain, molette = son seuil, double-clic = solo, lignes verticales à glisser = fréquences. Touches [ et ] = bande, S = solo, X = bypass. La courbe montre le vrai traitement.
- Dans le menu des effets : nouvelle catégorie **Multibande**. 49 presets d'usine en anglais.
- Pas encore : de-esser multibande, suréchantillonnage dans la Saturation multibande, bandes flottantes de Doc C6.

### Vérifié par les tests
- **894 tests automatiques réussis, 0 échec**, dont 14 pour la famille Multibande et 28 pour la Dynamique.
- Mesuré : le partage en bandes ne change pas le son (0,00 dB), la courbe de l'écran colle au son (0,03 dB au plus), sidechain par bande, égaliseur dynamique, graves propres, Maxim : l'aigu baisse de 1,97 dB au lieu de 12,43 dB sous les coups de grave.
- Ancien plugin **Saturation** corrigé : avec beaucoup de saturation, l'exciter et le volume constant coupé, il pouvait sortir à +24 dBFS. La part de l'exciter est maintenant arrondie au-delà de 0 dBFS. Les réglages normaux et les anciens projets sonnent pareil.

### À vérifier sur ton Mac
1. Sur une voix : menu **Multibande > Doc C4**, preset « Vocal Body and Air ». Dans les inserts, le nom seul.
2. Clique la bande **Aigus**, double-clic pour l'écouter seule, puis tire une ligne verticale.
3. **Doc C6** : passe le Sub en Sidechain, branche la piste du kick : les graves se poussent.
4. **MB Pro** : choisis 6 bandes, essaie le mode Expandeur sur une prise bruyante.
5. **Maxim** sur le Master : compare BANDES Large et 4.
6. Afficher 150 %, ferme, rouvre : toujours 150 %. **Rien de cassé** : prises, export, console, routage, Dynamique, Comp Pro.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
