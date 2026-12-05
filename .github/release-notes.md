## DOC ART STUDIO - studio voix - V1, étape 3 corrigée : la boucle et les couloirs de prises

### La boucle, corrigée dans le moteur audio (comme dans Cubase)
- Allumer ou éteindre la boucle pendant la lecture ne déplace plus la tête de lecture.
- Avant la zone : la lecture avance normalement, entre dans la boucle, puis revient au début de la zone à la fin.
- Après la zone : la lecture continue, sans boucler.
- Lancer la lecture ou cliquer dans la règle, même hors de la zone : la lecture part de là.
- Glisse sur la règle pour choisir la zone. Touche **L** ou bouton boucle pour l'allumer. Touche **P** : la boucle prend la place du clip sélectionné.

### Les couloirs de prises (comme les Take Lanes de Cubase)
- Chaque nouvelle prise arrive dans **son propre couloir**, empilé sous la piste. Rien n'est jamais effacé : les anciennes prises restent dans leurs couloirs.
- En boucle, chaque passage donne une prise, chacune dans son couloir.
- La dernière prise est jouée au départ. Ensuite, c'est toi qui choisis :
  - **Clic** sur un morceau d'une prise : il est gardé à cet endroit.
  - **Glisser** sur un passage : seul ce passage est gardé dans cette prise (petit fondu aux raccords).
  - **Clic sur le nom** du couloir (à gauche) : toute la prise est gardée.
- **S** : écouter une prise seule (ton montage ne change pas). **L'œil** : masquer un couloir.
- **Clic droit sur une prise** : garder ce passage ou toute la prise, copier ou déplacer le passage ou la prise vers une **nouvelle piste** (seulement quand tu le demandes), monter ou descendre le couloir, masquer, supprimer la prise.
- **Clic droit sur la piste** : afficher les prises masquées, supprimer les morceaux non gardés.
- Les morceaux non gardés sont seulement rendus muets : tu peux changer tes choix à tout moment. Tout s'annule avec **Cmd+Z** (Ctrl+Z sur Windows).
- Tes sessions de l'étape 3 s'ouvrent avec leurs prises rangées en couloirs, et ce que tu entendais est gardé.

### Corrections
- **Lecture et Enregistrer ne restent plus bloqués** par une boucle allumée sans zone (ou trop petite) : la boucle s'éteint toute seule et un message l'explique. Glisser sur la règle crée toujours une vraie zone.
- **Carte son surveillée** : si elle ne fait pas tourner l'appli, un message le dit tout de suite, avec **Studio > Relancer la carte son**.
- **Mac : autorisation du micro** demandée dès l'ouverture. Sans elle, macOS bloque complètement une carte son qui a des entrées (comme la Volt) : ni lecture, ni enregistrement. Elle reste maintenant valable pour les prochaines versions.
- Les messages du moteur audio s'affichent en français dans la barre du bas.
- **La lecture ne s'arrête plus toute seule** (corrigé dans le moteur audio) : quand le Mac ou le PC fait apparaître un appareil (MIDI, casque, carte son) ou redémarre la carte son, la lecture continue au même endroit. C'est ce qui coupait la lecture au bout d'une demi-seconde sur les Mac Apple Silicon.
- **Un clic dans la règle n'est plus perdu** (corrigé dans le moteur audio) : même si la carte son est en pause à ce moment-là, Lecture part bien de l'endroit cliqué.
- **Lecture surveillée** : si elle est lancée mais n'avance pas, l'appli la relance toute seule, puis relance la carte son. Si rien n'y fait, un message explique ce qui bloque.
- **Studio > Tester la carte son (diagnostic)** : en 40 secondes, l'appli teste la lecture, la boucle et l'enregistrement avec ta carte son, rouvre ta session et affiche le rapport (aussi enregistré sur le Bureau).

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.
3. Au premier lancement, quand le Mac demande l'accès au micro : **Autoriser**. Si tu avais refusé : ouvre **Terminal**, colle `tccutil reset Microphone com.docart.studio`, appuie sur Entrée, puis relance l'appli.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
