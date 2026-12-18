## Inspecteur de piste

Cette version est la plus récente. Elle ajoute l'inspecteur de piste, à gauche des pistes.

### Ce qui est nouveau
- **Afficher / masquer** : bouton dans la barre du haut, **Alt+I**, ou menu **Fenêtre**. Ton choix est gardé dans la session. Les anciens projets s'ouvrent avec l'inspecteur affiché. La console (F3) prend toute la place ; l'inspecteur revient quand tu la fermes.
- **Il suit la piste choisie** : clique sur une piste ou un dossier, ses réglages s'affichent.
- **Nom** (double-clic) et **couleur**, avec Cmd+Z.
- **Couper, solo, armement, écoute, volume, panoramique** : les vrais réglages de la console.
- **Automation** : mode (Lecture, Touch, Latch, Écriture), bouton **Lire**, bouton **Courbes**.
- **Entrée et sortie actuelles**, avec les choix qui existent déjà.
- **Inserts** : un clic ouvre l'effet sans ouvrir la console. **Envois** visibles.
- **Préréglages de piste** : les chaînes d'effets existantes.
- Pas encore dans le logiciel : le délai de piste, et les préréglages de piste complets (seulement les chaînes d'effets).

### Vérifié par les tests
- **776 tests automatiques réussis**, dont 18 nouveaux pour l'inspecteur. Un seul test, ancien et instable (la récupération de la sauvegarde automatique), a échoué une fois sur deux ; relancé seul, il réussit.

### À vérifier sur ton Mac
1. **Alt+I** et le bouton du haut masquent puis remettent l'inspecteur ; enregistre, rouvre : ton choix est gardé.
2. Clique sur plusieurs pistes et un dossier : l'inspecteur suit.
3. Renomme (double-clic), change la couleur, puis Cmd+Z.
4. Couper, solo, armement, écoute, volume, panoramique.
5. Automation en Écriture : bouge le volume pendant la lecture ; essaie **Lire** et **Courbes**.
6. Ajoute un effet et ouvre-le depuis l'inspecteur ; charge un **préréglage de piste**.
7. F3 puis F3 : l'inspecteur revient. Ouvre un ancien projet : rien d'autre n'a changé.
8. **Rien de cassé** : prises, boucle, menus, formes d'onde, export MP3/WAV, justesse en direct, Cmd+Z, automation.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
