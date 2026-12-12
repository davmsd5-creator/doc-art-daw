## DOC ART STUDIO - studio voix - V5 « Outils intelligents », étape 3 : le master pour le streaming

C'est la dernière étape du plan : DOC ART STUDIO va maintenant de l'enregistrement de ta voix jusqu'au master prêt pour Spotify, YouTube, Deezer et Apple Music.

### Projet > Préparer le master pour le streaming
1. Le studio rend ton morceau tel quel et le **mesure comme les plateformes** : la loudness en **LUFS** (norme ITU-R BS.1770, celle de Spotify et YouTube), la **crête réelle** en dBTP (les crêtes entre les échantillons, celles qui saturent après la conversion en MP3 ou AAC) et la plage de loudness.
2. Il essaie l'effet **DOC ART Master** avec plusieurs réglages de Gain jusqu'à tomber sur **-14 LUFS**, avec une crête réelle sous **-1 dBTP** (le conseil de Spotify).
3. Il met DOC ART Master à la fin des effets du Master avec le bon Gain, remet le fader du Master à 0 dB (il agit après), puis **vérifie sur un vrai rendu** : les chiffres affichés sont ceux du vrai résultat.
4. La fenêtre montre **avant / après** et explique tout, comme une formation : ce que veut dire LUFS, pourquoi -14, la crête réelle, ce que fait chaque réglage, et quoi écouter ensuite.
5. **Exporter le master** : WAV 24 bits, 44,1 kHz, dans le dossier Exports de ta session (« Ma session - master.wav »), avec ses chiffres vérifiés.

Rien ne change dans ta session pendant le calcul. À la fin, **Cmd+Z remet tout** comme avant (une seule action).

### L'effet DOC ART Master (console, F3, case d'effet du Master)
- **Gain** : le volume qui entre (c'est lui que « Préparer le master » règle).
- **Coupe-bas**, **Grave**, **Air** : le ton, en douceur (infra-basses, chaleur vers 100 Hz, brillance vers 10 kHz).
- **Colle** : un compresseur lent qui soude la voix et le beat.
- **Plafond** : le limiteur à crête réelle (il regarde 2 ms en avance) ; -1 dBTP par défaut.
- Vumètres : loudness **intégrée** (tout le morceau, depuis le début de la lecture), **court terme** (3 s), **momentanée**, crête réelle, et ce que font le limiteur et la colle.
- Réglages tout prêts : Streaming naturel, Afro / kizomba (chaud), Voix devant (brillant), Doux (garde les nuances), Serré (plus de punch), Neutre.

### Corrigé
- Quelques textes avec des accents s'affichaient mal (menu « Mes réglages », bulle d'aide des couleurs, quelques messages) : réparé.
- Exporter (Cmd+E) : avec DOC ART Master allumé, « Normaliser le mix » est éteint (c'est le master qui règle le volume).

### Toute la V5
- **Étape 1** : le tempo et la tonalité du beat trouvés tout seuls à l'import.
- **Étape 2** : Projet > Proposer un mix des voix (volumes, place, effets, envois, expliqués).
- **Étape 3** : le master pour le streaming.

Et tout ce qu'il y avait avant : la V1 (enregistrer, prises, pistes, éditer, console, exporter), la V2 (DOC ART Voix, DOC ART Justesse, mes réglages), la V3 (Accorder : notes, retouches, harmonies, MIDI) et la V4 (aligner, respirations, DOC ART Nettoyage).

### Mac
1. Télécharge `DOC-ART-STUDIO-Mac.zip`, double-clique dessus, puis glisse **DOC ART STUDIO** dans **Applications** (remplace l'ancienne).
2. Si macOS la bloque : **Réglages Système > Confidentialité et sécurité**, tout en bas, **Ouvrir quand même**.

### Windows
1. Télécharge `DOC-ART-STUDIO-Windows.zip`, clic droit > **Extraire tout**, puis double-clique sur **DOC ART STUDIO.exe**.
2. Si Windows affiche « Windows a protégé votre ordinateur » : **Informations complémentaires** puis **Exécuter quand même**.
