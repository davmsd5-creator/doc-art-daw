## Correction A — prises, boucle et coupe des silences

Cette version est la plus récente. Elle corrige ce que tu as trouvé en testant la phase 2B sur ton Mac.

### Ce qui est corrigé
- **Prises nommées** : les passages d'une boucle s'appellent **Prise 1, Prise 2, Prise 3**, dans l'ordre où tu as chanté.
- **Descendre une seule prise** : glisse une prise sous la dernière piste. **Elle seule** part sur une nouvelle piste, qui porte son nom (par exemple « Prise 2 ») ; les autres prises restent sur leur piste. Une prise déjà seule sur sa piste ne crée plus de piste en plus. **Cmd+Z** annule d'un coup. En secours : clic droit sur le clip > **Descendre sur une nouvelle piste**.
- **Déplacer à gauche ou à droite** : un simple glisser ne bouge que le bloc que tu tiens. Pour bouger plusieurs blocs ensemble : **Maj + glisser**.
- **Prise précédente visible en boucle** : pendant l'enregistrement en boucle, à partir du 2e passage, la prise qui vient de finir reste affichée en haut de la ligne (« Prise 1 (terminée) »), celle que tu chantes en dessous.
- **Boucle sur la règle** : **double-clic** sur la zone de boucle pour l'allumer ou l'éteindre. La zone et la tête de lecture ne bougent pas. Glisser le milieu, tirer les bords et le simple clic marchent comme avant.
- **Départ avant la boucle** : boucle allumée, place le curseur avant la boucle et lance l'enregistrement. La tête part du curseur, tu entends l'avance, puis elle entre dans la boucle. Attention : ce que tu chantes pendant l'avance **n'est pas enregistré**, la prise commence au début de la boucle.
- **Coupe des silences** : plus de fenêtre automatique après un enregistrement (l'option existe toujours, décochée). L'outil reste sur **Alt+S** et dans le clic droit sur le clip. Mesure plus fine (toutes les 5 ms) : la fin d'une phrase qui s'éteint doucement n'est plus coupée.

### Vérifié par les tests
- **729 tests automatiques réussis sur 729**, dont des nouveaux pour les 4 points (dont un vrai enregistrement en boucle avec départ avant la boucle, sur une carte son simulée).

### À vérifier sur ton Mac
1. **Prises** : enregistre 3 prises en boucle. Vérifie les noms Prise 1, 2, 3. Descends la Prise 2 sous les pistes : une seule piste « Prise 2 » apparaît, les autres prises restent. Puis Cmd+Z.
2. **En boucle** : pendant le 2e passage, la prise finie doit rester visible au-dessus de celle en cours.
3. **Règle** : double-clic sur la boucle (elle s'éteint), encore (elle se rallume). Puis curseur avant la boucle et enregistrement : écoute l'avance, vérifie que la prise commence au début de la boucle.
4. **Silences** : après un enregistrement, aucune fenêtre ne doit s'ouvrir. Alt+S l'ouvre.
5. **Rien de cassé** : clic droit dans la zone vide sous les pistes, déplacer la boucle sur la règle, Cmd+Z, Alt + flèches et Cmd + Alt + flèches pour la hauteur.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
