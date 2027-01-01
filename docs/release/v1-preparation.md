# Préparer la sortie de la v1

État du 20 décembre 2026. Tout ce qui peut l'être est prêt sur `patch_release`.
La v1 n'est **pas lancée** : aucun tag, aucune promotion vers `main`, aucune
publication. Ces étapes demandent l'accord de l'utilisateur, après ses contrôles.

[Notes de version](v1-notes.md) ·
[Résumé de validation](validation-summary.md) ·
[Feuille de route](../architecture/roadmap-stable.md)

## 1. Ce qui reste à contrôler par l'utilisateur

Ce sont les bloquants de la feuille de route. Chacun peut être levé par un essai,
ou déplacé après la v1 par une décision de l'utilisateur.

| Contrôle | Ce qu'il faut faire | Issue |
| --- | --- | --- |
| Clics dans « Affiner » | Tracer une zone, **Affiner**, puis ajouter et retirer une partie au clic | [#41](https://github.com/KimntexX/IPR/issues/41) |
| Anglais | Parcourir toute l'application en anglais | [#37](https://github.com/KimntexX/IPR/issues/37) |
| Installateur Windows | Mise à niveau depuis `v0.9.154-beta`, désinstallation, compte standard, chemin avec accents | [#33](https://github.com/KimntexX/IPR/issues/33) |
| Linux | Ouvrir, retoucher et exporter un CR2 et un CR3 sur trois vrais bureaux | [#88](https://github.com/KimntexX/IPR/issues/88) |
| Retouche | Revoir une ligne, un contour fin et une grande zone | [#28](https://github.com/KimntexX/IPR/issues/28) |
| Empilement | Rafale du 60D | [#23](https://github.com/KimntexX/IPR/issues/23) |
| Panorama | Vrai panorama vertical, série plein format du R6 Mark III | [#25](https://github.com/KimntexX/IPR/issues/25) |
| Objectif | Photo au Sigma 70-200 nette jusque dans les coins | [#26](https://github.com/KimntexX/IPR/issues/26) |
| Bruit | Séance indépendante selon le protocole | [#34](https://github.com/KimntexX/IPR/issues/34) |
| Rendus | Aberration chromatique corrigée sur un cas réel (fin de P1) | [#29](https://github.com/KimntexX/IPR/issues/29), [#31](https://github.com/KimntexX/IPR/issues/31) |

## 2. Numéro de version

Forme `v1.0.X`. `X` continue le compteur cumulé des patchs, sans revenir à zéro :
le dernier tag est `v0.9.211-beta`. Au 24 décembre, dix patchs le suivent :
retrait de macOS Intel, clics dans « Affiner », barre du panneau Informations,
noms de l'historique, vignettes du ruban filtré, image d'une autre photo après
une navigation rapide, déplacement au clic molette et liste des clics
d'« Affiner », liste des clics d'objet et pinceau en pixels, puis menus des
masques repliables, à la suite sous la liste, et noms de masques distincts,
soit `v1.0.221`. Recompter au moment de poser le tag.

## 3. Ordre de sortie

1. **Fusionner** `patch_detection_engine`, puis `patch_release`, dans `dev`
   (`--no-ff`) et pousser `dev`.
2. Attendre la **CI complète verte** sur ce commit de `dev`.
3. Poser et pousser le tag `v1.0.X` sur ce commit.
4. **Promouvoir** vers `main`, après un essai à blanc :

   ```bash
   python scripts/promote_main.py --source <sha-dev> --label v1.0.X
   git switch main_promotion && git pull --ff-only origin main_promotion
   python scripts/promote_main.py --source <sha-dev> --parent main_promotion \
     --label v1.0.X --ci-run-id <exécution-CI> --write
   git push origin main_promotion
   gh pr create --base main --head main_promotion
   ```

5. Fusionner la PR quand sa CI de production est verte, puis poser le tag
   `release-v1.0.X` sur ce commit exact de `main`.
6. Lancer le workflow **Publish verified production release** avec ce tag :
   d'abord `publish=false`, contrôler les paquets, puis `publish=true`.
7. Coller les [notes de version](v1-notes.md) dans la release GitHub.
8. Vérifier le **site** : il relit les releases et propose la v1 de lui-même.
   Retirer « Bêta » des textes de l'accueil.
9. Mettre à jour les issues closes par la v1 et la matrice de validation.

## 4. Répétition locale du paquet Windows

Commande de la release, avec le moteur et les modèles d'IA conservés hors du
dépôt dans `ipr-neural` :

```bash
python scripts/ci.py --action all --profile production --mode standalone \
  --windows-installer --version v1.0.X --qt-root C:/Qt/6.11.2/msvc2022_64 \
  --neural-sdk-dir <ipr-neural>/sdk --neural-model <ipr-neural>/model/denoise.onnx \
  --cmake-arg=-DIPR_SEGMENTATION_MODEL_DIR=<ipr-neural>/segmentation
```

Sur un poste avec vcpkg, ajouter `--runtime-dir <vcpkg>/installed/x64-windows/bin`,
`--cmake-arg=-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake` et
`--cmake-arg=-DVCPKG_MANIFEST_MODE=OFF`. Pour l'installateur, donner le dossier
de Qt Installer Framework (`binarycreator`, `repogen`) dans `IPR_IFW`. Les dossiers de build et de sortie
doivent être neufs.

**Répétition du 20 décembre 2026, réussie** (étiquette d'essai `v1.0.215`, paquets
gardés en local, non publiés) :

| Contrôle | Résultat |
| --- | --- |
| Archive portable | 198 Mio, démarre sans Qt ni outil de développement dans le `PATH` |
| Installateur | 180 Mio, 222 fichiers, sans droits administrateur |
| Installation dans un dossier au nom accentué | Réussie, l'application démarre |
| Désinstallation | Réussie, aucun fichier ni raccourci restant |
| Contenu | Moteur ONNX, DirectML, modèles de débruitage et de détection, licences |

Cette répétition ne remplace pas la CI de production ni les essais de
l'utilisateur. La mise à niveau depuis la bêta n'a pas été essayée.

## 5. Point ouvert avant le tag

`uiPreferencesQmlTests` (et sa variante au style Windows) a planté deux fois au
démarrage, en une à deux secondes, sur environ six passages complets de `ctest -j 8`
les 20 et 22 décembre. Jamais reproduit seul, à deux, ni sous le débogueur ; Windows
n'en garde pas de trace. La CI complète du commit à étiqueter doit être verte ; si le
plantage y revient, en chercher la cause avant la sortie.

## 6. Limites annoncées

- Paquets Windows non signés : Windows peut avertir au premier lancement.
- macOS Apple Silicon expérimental, jamais essayé sur un Mac.
- IA sous Windows seulement.
- Boîtiers validés : EOS 60D et EOS R6 Mark III.
