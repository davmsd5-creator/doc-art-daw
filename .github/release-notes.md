## Phase 2A — Base utilisable : projet vide, hauteur des pistes, prises en boucle

Cette version est la plus récente. Elle sert à tester DOC ART STUDIO avec ta vraie voix et ta carte son.

### Ce que contient cette version
- **Le moteur (étape 9) et la Bibliothèque** sont intégrés : indicateur de charge du processeur et des décrochages, latence affichée, réglages qui glissent sans clic, presets, collections et chaînes vocales.
- **Le cahier des charges complet et l'audit de la phase 0** sont rangés dans le dossier `docs/` du projet.
- **Projet neuf totalement vide** : une nouvelle session ne crée plus aucune piste, aucun groupe, aucun retour d'effet ni aucune chaîne. Sur l'écran d'accueil, le choix **Modèle** est réglé sur « Projet vide (aucune piste) ». Le modèle **« Production vocale »** (Beat, Lead, Double, Backs, Chœurs, Ad-libs, Reverb, Delay, Bus Voix) n'est créé que si tu le choisis.
- **Hauteur des pistes** : glisse le **bord bas de l'en-tête** d'une piste vers le haut ou le bas, ou fais un **clic droit** sur l'en-tête > **Hauteur de la piste** : petite, moyenne ou grande, pour une piste ou pour toutes. La hauteur de chaque piste est gardée dans la session.
- **Prises en boucle sans pistes automatiques** : chaque prise va dans un couloir de prises de la piste. Aucune piste n'est créée toute seule, et les couloirs ne s'ouvrent plus tout seuls (bouton « couloirs » de la piste pour les voir). Déplacer une prise ne déplace pas les autres. Tu peux envoyer une prise, une à la fois, vers une nouvelle piste : elle y bouge seule et les prises d'origine restent dans leurs couloirs.

### Vérifié par les tests
- **637 tests automatiques réussis sur 637**, dont 41 nouveaux pour cette version (projet vide, modèle sur demande, ancien projet ouvert sans changement, hauteur des pistes, prises en boucle).

### À vérifier sur ton Mac
1. **Projet neuf vide** : crée une nouvelle session sans choisir de modèle. Aucune piste ne doit apparaître.
2. **Hauteur des pistes gardée** : change la hauteur de quelques pistes, enregistre, ferme puis rouvre. Les hauteurs doivent être les mêmes.
3. **Prises en boucle avec ta vraie voix** : enregistre plusieurs prises en boucle sur une piste. Aucune nouvelle piste ne doit être créée toute seule.
4. **Descendre une prise** : envoie une prise vers une nouvelle piste, puis déplace-la. Elle doit bouger seule, sans rien changer sur la piste d'origine.
5. **Ancien projet** : ouvre un de tes anciens projets. Rien ne doit manquer.

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
