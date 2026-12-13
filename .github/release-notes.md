## DOC ART STUDIO V6 - étape 7 : la sécurité des projets (sauvegarde automatique, récupération, historique, fichiers manquants)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### Sauvegarde automatique
- Toutes les 2 minutes, si la session a changé, le studio en garde une copie dans le dossier **Sauvegardes automatiques** à côté de ta session (les 10 dernières). Ton fichier de session, lui, ne change que quand tu enregistres.
- **Fichier > Revenir à une sauvegarde automatique** : la liste des copies avec leur heure ; un clic rouvre la session telle qu'elle était, avec ses sons.
- Si tu fermes en choisissant « Ne pas enregistrer », les copies plus récentes sont mises de côté : on ne te les reproposera pas.

### Récupération après un incident
- Si le studio s'arrête (panne, coupure de courant, plantage) avec une session ouverte, au démarrage suivant il te propose de **récupérer la dernière sauvegarde automatique**, ou d'ouvrir la session telle qu'elle était enregistrée.
- À l'ouverture d'une session, si une sauvegarde automatique est plus récente que ton fichier, le studio te le dit.

### Historique des modifications
- **Édition > Historique** (Cmd+Maj+H) : toutes les actions de la session, de la plus ancienne à la plus récente. Un clic sur une ligne revient à ce moment-là ; ce qui suit passe en gris et se refait d'un clic.

### Les fichiers audio
- À l'ouverture, le studio dit quels sons sont **introuvables** (session déplacée, disque débranché) et propose de les **rechercher dans un dossier** (Fichier > Rechercher les fichiers audio manquants) : ils sont recopiés dans le dossier Audio de la session et rebranchés, y compris ceux des prises supprimées.
- **Fichier > Rassembler les fichiers audio** : les sons rangés ailleurs sur l'ordinateur sont copiés dans le dossier Audio de la session, pour qu'elle soit complète (à emporter, à sauvegarder).
- **Fichier > Enregistrer une nouvelle version** (Cmd+Alt+S) : « Ma chanson-02 », « Ma chanson-03 »... dans le même dossier ; la précédente reste intacte.

### Tests
527 tests automatiques, dont 13 pour cette étape : sauvegarde automatique (et rien de nouveau si rien n'a changé), limite de 10 copies, récupération après un arrêt simulé, copies mises de côté après « Ne pas enregistrer », sons introuvables repérés puis retrouvés dans un dossier (y compris dans les prises supprimées), session qui se rejoue ensuite, sons rassemblés, historique (retour en arrière puis en avant), nouvelle version.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
