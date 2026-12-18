## Automation complète

Cette version est la plus récente. Elle complète l'automation.

### Ce qui est nouveau
- **Envois automatisables** : un couloir « Envoi vers ... ». En Touch, Latch ou Écriture, tenir la barre d'un envoi dans la console pendant la lecture écrit sa courbe. En Lecture, la courbe pilote le réglage toute seule.
- Volume, panoramique, **groupes**, groupes d'effets et réglages des effets déjà présents : tous automatisables. Valeurs avec la virgule (« 1,25 kHz »).
- **Alt+glisser** dans un couloir : dessiner la courbe à main levée (un seul Cmd+Z l'efface).
- **Maj+glisser** un point : réglage fin, dix fois plus précis, le temps ne bouge pas.
- **Couper / rallumer sans perdre les courbes** : une courbe (Alt+clic sur son nom), toute une piste (**Maj+A**), tout le projet (**Cmd+Maj+A**).
- **Effacer** une courbe ou toute l'automation d'une piste : compte exact, confirmation, Cmd+Z.
- **Copier l'automation** vers une autre piste (clic droit > Automation de la piste).
- Tout est gardé dans la session. Un projet vide n'a aucune automation.
- Pas encore dans le logiciel : l'automation du Master.

### Vérifié par les tests
- **833 tests automatiques réussis, 0 échec**, dont 16 nouveaux pour l'automation.

### À vérifier sur ton Mac
1. Un envoi en Touch : lance la lecture, tiens puis lâche la barre d'envoi dans la console. La courbe s'écrit, puis le niveau d'avant revient.
2. Dans un couloir : Alt+glisser pour dessiner, puis Cmd+Z.
3. Maj+glisser un point : réglage fin.
4. Alt+clic sur le nom d'un couloir, puis Maj+A sur la piste, puis Cmd+Maj+A : aucune courbe perdue.
5. Clic droit > Automation de la piste > Effacer toute l'automation : compte, confirmation, puis Cmd+Z.
6. Copie l'automation vers une autre piste.
7. Enregistre, ferme, rouvre : tout est retrouvé. **Rien de cassé** : prises, boucle, export, console, routage et groupes.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
