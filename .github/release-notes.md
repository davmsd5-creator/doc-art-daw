## DOC ART STUDIO V6 - étape 9 : le moteur (charge processeur, décrochages, latence, test de charge 48 pistes)

La V6 transforme DOC ART STUDIO en studio pro. Chaque étape a sa page ; celle-ci est la plus récente.

### Voir si le moteur tient
- Dans la barre du haut, le nouvel indicateur **PROCESSEUR** montre la charge du processeur et le nombre de **décrochages** audio depuis l'ouverture du studio (par exemple « 12 % · 0 décroch. »). Il passe en rouge si ça décroche ou si le processeur sature. Un clic dessus ouvre la fenêtre **Carte son**.
- La fenêtre **Carte son** (Studio > Carte son, ou la roue dentée) affiche maintenant en direct : la carte, la fréquence, le **tampon** (en échantillons et en millisecondes), la **latence** d'entrée, de sortie et aller-retour (le retard que tu entends au casque quand tu t'écoutes en enregistrant), la charge et les décrochages. La barre du bas montre aussi la latence et les décrochages.
- Si ça craque pendant le mixage : monte le tampon (512 ou 1024). Pour chanter sans retard : tampon bas (128 ou 256). L'indicateur te dit tout de suite si ça tient.

### Des réglages sans clic
- Tous les réglages des effets DOC ART **glissent en douceur** (~20 ms) quand tu tournes un bouton, quand une automation bouge ou quand tu charges un réglage : plus de petits clics dans le son.

### Vérifié par les tests
- **Enregistrement multipiste** : 4 pistes armées sur 4 entrées différentes, enregistrées en même temps, chacune avec son propre son — vérifié automatiquement.
- **Test de charge** : 48 pistes avec trois effets DOC ART chacune (144 effets), lecture et rendu du mix mesurés, sans erreur et sans saturer.
- 574 tests automatiques au total, dont 20 pour cette étape.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
