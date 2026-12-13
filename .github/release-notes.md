## DOC ART STUDIO V6 - étape 6 : tes plugins VST3 / AU (catégories, chaînes d'effets, réglages, plugins introuvables)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### Tes plugins rangés
- Dans le menu des effets (clic sur une case vide de la console), tes plugins VST3 / AU sont rangés **par catégorie**, comme les effets DOC ART : EQ, Dynamique, Espace, Couleur, Stéréo, Voix, Restauration, Master, Modulation, Outils (d'après la catégorie donnée par le fabricant, sinon d'après le nom du plugin), et toujours **par marque**.

### Les chaînes d'effets
- Les effets d'une piste (DOC ART, VST3, AU, dans l'ordre, avec tous leurs réglages) s'enregistrent sous un nom : clic sur une case d'effet > **Chaînes d'effets** > Enregistrer.
- On les recharge sur n'importe quelle piste de n'importe quel projet : en **remplaçant** les effets en place, ou **à la suite**. L'automation n'en fait pas partie. Un seul Cmd+Z annule.
- Vérifié : la chaîne rechargée sonne exactement comme l'originale.

### Les réglages des plugins VST3 / AU
- Clic droit sur un effet > **Réglages** : enregistrer le réglage actuel (tout l'état du plugin, pas seulement ses boutons) et le retrouver dans tous tes projets, les **réglages d'usine** du plugin, et pour les VST3 les fichiers **.vstpreset** des fabricants. Chaque changement s'annule.

### Les plugins introuvables
- Un projet fait sur un autre ordinateur (ou un plugin désinstallé) : à l'ouverture, le studio dit quels plugins manquent et sur quelles pistes ; ils apparaissent **en rouge** dans la console ; **le son passe quand même** ; leurs réglages **restent dans le projet**. Dès qu'une recherche de plugins (Studio > Rechercher mes plugins) les retrouve, ils reviennent tout seuls avec leurs réglages.

### Correctif Mac (étape 4)
- Sur Mac, rouvrir une session après avoir choisi une piste pouvait arrêter le studio (la barre de menus du Mac retenait la piste). Corrigé et vérifié par un test.

### Tests
514 tests automatiques, dont 13 pour cette étape : catégories de 11 plugins connus, menu rangé par catégorie et par marque, chaîne enregistrée, rechargée en remplaçant ou à la suite, limitée à 8 cases, annulée, son identique (écart -175 dB), plugin introuvable repéré, son qui passe, réglages gardés à la réouverture, barre de menus qui ne retient aucune piste.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
