# V1 — Étape 5 : édition des clips

Cette étape commence par une petite couche commune d'opérations non destructives
pour les clips sélectionnés : couper au curseur, déplacer sans changer la durée,
dupliquer après l'original, régler le gain et appliquer des fondus d'entrée/sortie.

Les fondus sont plafonnés à la moitié de la durée du clip et le gain est borné de
-60 dB à +12 dB. Chaque action crée une transaction Undo. Cette couche est
compilée avec le projet afin que les prochaines étapes puissent raccorder les
commandes et les gestes de l'interface sans réimplémenter ces règles.

## À faire pour terminer l'étape

- Relier ces opérations à des menus et raccourcis visibles.
- Ajouter le déplacement par glisser-déposer avec aimantation à la grille.
- Ajouter la découpe/suppression de plage et les poignées de fondu dans l'éditeur.
- Ajouter les marqueurs de sections (couplet, refrain) et des tests de lecture/rendu.
