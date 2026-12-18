## Phase 2B — Prises déplaçables, boucle sur la règle et coupe des silences

Cette version est la plus récente. Elle corrige ce que tu as trouvé en testant la phase 2A sur ton Mac, et ajoute la coupe automatique des silences.

### Corrections après ton test Mac
- **Boucle sur la règle** : tu la dessines toujours en glissant sur la règle. Tu peux maintenant la **déplacer** en glissant son milieu, et changer sa taille en glissant son **bord gauche ou droit**. Elle s'aimante sur les mesures. Dessiner ou déplacer la boucle **l'allume toute seule** ; le bouton Boucle marche toujours.
- **Prises sans couloirs imposés** : les couloirs ne s'ouvrent jamais tout seuls. Sur le clip de la piste, l'étiquette **« ▾ N prises »** permet de choisir la prise jouée, directement sur la piste.
- **Prise glissée vers le bas** : glisse une prise sous la dernière piste. Une **nouvelle piste indépendante** est créée avec cette prise, qui bouge ensuite seule ; l'originale reste sur sa piste. **Cmd+Z** annule. En secours : clic droit sur le clip ou sur une prise > **Envoyer vers une nouvelle piste**.
- **Déplacer une prise** ne déplace plus qu'elle.
- **Clic droit dans la zone vide** sous les pistes : le menu pour créer des pistes (audio mono, audio stéréo, groupe, effet, dossier, « Ajouter une piste... »).
- **Hauteur au clavier** : **Alt + flèche haut/bas** pour la piste choisie, **Cmd + Alt + flèche haut/bas** pour toutes les pistes. Glisser le bord bas de l'en-tête marche toujours.
- Attention : **Monter / descendre la piste** passe à **Cmd + Maj + flèche haut/bas** (Cmd + Alt sert maintenant à la hauteur).

### Phase 2B : coupe automatique des silences
- Après chaque prise, la fenêtre **« Couper les silences »** s'ouvre toute seule (tu peux décocher l'option dans la fenêtre). Sinon : **Alt+S** sur les clips choisis, ou clic droit sur le clip, ou menu Édition.
- Les zones qui seraient enlevées sont **hachurées** sur la piste : rien ne change avant **Appliquer** (Entrée). **Annuler** (Échap) ne touche à rien.
- Réglages : **seuil**, **marge avant**, **marge après**, **silence minimum**, **fondus anti-clic**.
- **La voix n'est jamais coupée** : une marge est gardée autour de tout ce qui dépasse le seuil, les petites pauses dans une phrase restent, une prise sans voix n'est jamais effacée, et ton fichier enregistré n'est jamais modifié.
- Tout s'annule d'un seul **Cmd+Z**.

### Vérifié par les tests
- **701 tests automatiques réussis sur 701**, dont 28 nouveaux pour les corrections et 36 nouveaux pour la coupe des silences.

### À vérifier sur ton Mac
1. **Boucle** : dessine-la sur la règle, déplace-la par son milieu, tire ses bords. Elle doit s'allumer toute seule.
2. **Prises** : enregistre 3 prises en boucle, choisis-en une avec l'étiquette « ▾ 3 prises ». Glisse une prise sous les pistes : nouvelle piste, l'originale reste. Puis Cmd+Z.
3. **Clic droit dans la zone vide** sous les pistes.
4. **Hauteur** : Alt + flèches, puis Cmd + Alt + flèches.
5. **Silences** : enregistre une phrase avec des blancs. La fenêtre s'ouvre ; bouge les réglages et regarde les hachures suivre ; Appliquer ; écoute qu'il n'y a pas de clic ; puis Cmd+Z.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
