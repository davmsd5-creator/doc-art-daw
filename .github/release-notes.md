## Routage et groupes

Cette version est la plus récente. Elle ajoute les groupes et le routage des pistes.

### Ce qui est nouveau
- **Plusieurs pistes sélectionnées** : Cmd+clic ajoute ou retire une piste, Maj+clic sélectionne jusqu'à elle. Le clic droit garde la sélection.
- **Clic droit sur les pistes** (aussi **Cmd+G** et menu **Projet**) : créer un groupe pour les pistes sélectionnées, un groupe vide, ou un **groupe d'effets** (Reverb, Delay, compression parallèle, vide). Tu choisis le nom et la couleur.
- **Routage automatique** : toutes les pistes sélectionnées sortent d'un coup vers le groupe. Un seul Cmd+Z annule tout.
- **Sortie claire** de chaque piste (groupe ou Master), changeable dans l'inspecteur et la console.
- **Un groupe est une vraie piste** : nom, couleur, couper, solo, volume, panoramique, vumètre réel, inserts, envois.
- **Envois** : éteint puis rallumé, il revient au même niveau. Pré ou post-fader. Copie des envois vers les pistes sélectionnées. Un groupe d'effets reçoit les envois à -12 dB, son retour va vers le Master ou le groupe choisi.
- **Aucune boucle de son** : un branchement qui ferait revenir le son est refusé, avec un message en français. Dans les menus, il est grisé.
- **Supprimer les pistes inutilisées** : compte exact, confirmation, Cmd+Z les remet.
- Tout est gardé dans la session. Un projet vide reste vide.
- Pas encore dans le logiciel : glisser une piste sur un groupe pour la router, supprimer toutes les pistes sélectionnées d'un coup avec la touche Suppr.

### Vérifié par les tests
- **816 tests automatiques réussis**, dont 19 nouveaux pour le routage. Un seul échec, le test de sauvegarde automatique, connu pour être instable. Relancé seul, il passe.

### À vérifier sur ton Mac
1. Cmd+clic et Maj+clic sur plusieurs pistes, puis clic droit > Créer un groupe pour les pistes sélectionnées. Vérifie le nom, la couleur et la sortie de chaque piste.
2. Cmd+G avec plusieurs pistes sélectionnées.
3. Crée un groupe d'effets Reverb depuis 2 voix, écoute, puis change son retour (Master ou groupe).
4. Essaie une boucle (groupe A vers B, puis B vers A) : refusée, avec le message.
5. Éteins puis rallume un envoi dans la console : il revient au même niveau.
6. Supprime les pistes inutilisées, vérifie le compte, puis Cmd+Z.
7. Enregistre, ferme, rouvre : le routage est gardé.
8. **Rien de cassé** : prises, boucle, menus, formes d'onde, export, justesse, Cmd+Z, automation, inspecteur, console.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
