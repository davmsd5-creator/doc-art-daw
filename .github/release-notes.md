## DOC ART STUDIO - studio voix - V1, étape 4 : les pistes

### Ajouter des pistes, sans limite
- Bouton **+** à côté de « PISTES » (en haut de la liste), **Projet > Ajouter une piste...** ou **Cmd+T** (Ctrl+T sur Windows).
- Choisis le type :
  - **Audio mono** : pour chanter (une voix, un micro). Elle prend une entrée mono de ta carte son.
  - **Audio stéréo** : pour un son stéréo (synthé, instru...). Elle prend une paire d'entrées (Entrée 1 + 2...).
  - **Groupe** : rassemble plusieurs pistes pour régler leur volume et leurs effets ensemble.
  - **Effet** : une piste d'effet (réverbe, écho...) où les pistes envoient un peu de leur son.
  - **Dossier** : pour ranger des pistes.
- Puis le **nom**, le **nombre** (par exemple 3 pistes « Chœur » donnent Chœur 1, 2 et 3), la **couleur**, l'**entrée** et la **sortie** (le Master, le Bus Voix ou un groupe).
- Les nouvelles pistes arrivent sous la piste sélectionnée (dans le dossier si un dossier est sélectionné). Pas de limite au nombre de pistes.
- Ta carte son : chaque entrée existe en mono (Entrée 1, Entrée 2...) et en paire stéréo (Entrée 1 + 2...).

### Gérer les pistes
- **Clic droit sur une piste** : renommer, couleur, sortie, envois vers les effets, dupliquer, monter, descendre, ranger dans un dossier, supprimer, passer en mono ou en stéréo.
- **Renommer** : double-clic sur le nom.
- **Dupliquer** (Cmd+Maj+D) : la copie arrive juste dessous, avec ses clips et la même sortie.
- **Supprimer** (Cmd+Maj+⌫) : l'appli demande d'abord si la piste a des clips, des pistes dedans ou des pistes qui y envoient leur son. Les pistes qui allaient dans un groupe supprimé partent là où il allait.
- **Réorganiser** : glisse l'en-tête d'une piste (à gauche) vers le haut ou le bas. Ou Option+Cmd+Flèche haut / bas.
- Tout s'annule avec **Cmd+Z**.
- Sur Windows : Ctrl à la place de Cmd, Alt à la place d'Option, Suppr à la place de ⌫.

### Groupes, effets et dossiers
- **Envoyer une piste vers un groupe** : clic droit > **Sortie**, puis le groupe. Une piste ne peut pas aller dans un groupe qui revient vers elle.
- **Envoyer vers une piste d'effet** : clic droit > **Envois vers les effets**, puis le niveau (de -24 dB à 0 dB, ou Coupé).
- La ligne d'un groupe montre qui y va et où il part. Celle d'un effet montre qui y envoie.
- **Couper un groupe (M)** marche comme dans Cubase (corrigé dans le moteur audio) : seul le groupe se tait, les envois vers les effets s'entendent toujours. Et il reste coupé même si tu mets en solo une piste qui va dedans.
- **Dossiers** : glisse une piste sur un dossier pour l'y ranger. La flèche ouvre ou ferme le dossier. M et S du dossier coupent ou isolent toutes ses pistes. Ranger une piste dans un dossier ne change pas où va son son.
- Tes sessions des étapes précédentes s'ouvrent comme avant.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.
3. Au premier lancement, quand le Mac demande l'accès au micro : **Autoriser**. Si tu avais refusé : ouvre **Terminal**, colle `tccutil reset Microphone com.docart.studio`, appuie sur Entrée, puis relance l'appli.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
