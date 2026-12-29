# Matrice de validation des réglages

**Dernière relecture documentaire :** 1er novembre 2026, synchronisation avec `dev` (`2facc24`). Les corrections de statut ci-dessous n'ajoutent aucune nouvelle campagne ni validation photographique. **Mise à jour du 15 novembre 2026** (`v0.8.143-beta`, `dev` `919186f`) : lignes Base colorimétrique, Netteté et Correction d'objectif ; les autres lignes ne sont pas relues. **Mise à jour du 7 décembre 2026** (`v0.9.188-beta`, `dev` `ccd6b08`) : interface de la v1, styles d'IPR, format des recettes, préférences, ruban et qualification du bruit ; les autres lignes ne sont pas relues. **Mise à jour du 10 décembre 2026** (`v0.9.200-beta`, `dev` `302e5e3`) : lignes Envoi vers un drive, Voir sans un réglage et Dossiers synchronisés ; les autres lignes ne sont pas relues.
**Légende :** Validé = protocole, export et conclusion disponibles ; À revalider = changement de pipeline ou corpus insuffisant ; À faire = fonction présente mais sans recette complète.

**Port du 15 octobre 2026 :** le master est Rec.2020 linéaire D65. Tous les
verdicts photographiques sRGB historiques ci-dessous sont des antécédents,
pas une revalidation sous Rec.2020. Les invariants automatisés et les neutres
ont leur contrôle propre ; la qualification courante doit être lue par groupe et campagne. Les campagnes
Lumières des 18–21 octobre sont postérieures au port et ont leur verdict propre,
avec la réserve HL explicitement maintenue.

**Interface de la v1, 3 au 7 décembre 2026.** Lots P4 à P8 de la [feuille de route de la stable](../architecture/roadmap-stable.md#3-priorités-de-la-première-stable), chacun contrôlé par l'utilisateur avant sa fusion dans `dev` : préférences et raccourcis, interface en anglais et développement signé choisi par boîtier (`v0.9.168-beta`), revue des messages (`v0.9.169-beta`), infobulles d'aide. Puis les points d'ergonomie de la v1 (`v0.9.185-beta`) et le filtre du ruban (`v0.9.187-beta`). Le contrôle de toute l'application en anglais reste à faire ([issue #37](https://github.com/KimntexX/IPR/issues/37)). P3 (`ImageEditor` en cadenceur) est arrêté pour la v1 ([issue #77](https://github.com/KimntexX/IPR/issues/77)).

**Sortie d'OpenCV, O6 et #31, 29 novembre 2026.** Banc sur deux RAW du
60D et deux du R6 Mark III, de `v0.7.122-beta` à `v0.7.128-beta`
puis à `dev` (`1213ade`). La qualification reste partielle. L'alignement
grossier des deux boîtiers et le panorama horizontal du 60D ont été mesurés.
Les écarts d'optique et de rendu, les mesures aperçu/export avec masque et
les cas restant à contrôler figurent dans le
[rapport de revalidation P1](../architecture/roadmap-couche-image-sans-opencv.md#8-revalidation-photographique-p1--29-novembre-2026).

**Sortie d'OpenCV, O6 et #31, 5 décembre 2026.** Rejeu du Canon EOS 60D et
du Canon EOS R6 Mark III entre `v0.7.122-beta` et le moteur de `dev`
`1dcc35b`. Revue de l'utilisateur le 5 décembre : 81 cas sur 86 conviennent et aucun n'est jugé faux ; aucune correction
de rendu n'est demandée. Le 7 décembre, les blancs, les noirs et la courbe de `6V1A0032` (écart de 40 niveaux
sur 65 535 au plus) sont jugés conformes : 84 cas sur 86. Les deux piles du 60D mesurées sur `IMG_9429` à
`IMG_9432` restent sans verdict. [Réponses](raw/p1-o6-revue-utilisateur-v001-20261205T132953Z.json),
[v002](raw/p1-o6-revue-utilisateur-v002-20261207T122639Z.json). Le
[rejeu du 5 décembre](../architecture/roadmap-couche-image-sans-opencv.md#rejeu-o6-et-31--5-décembre-2026)
relie les mesures et la liste des cases de suivi. L'oracle analytique
valide les déformations bilinéaire et bicubique à 10⁻⁵ en unités de
signal. [Issue #29](https://github.com/KimntexX/IPR/issues/29) ·
[Issue #31](https://github.com/KimntexX/IPR/issues/31)

**Optique R6 Mark III, 30 novembre 2026.** Comparaison Lightroom sur
`6V1A0032`, 24 mm et f/5,6. Le TIFF confirme le profil intégré
« Camera Settings ». IPR attribue 22,3 mm au capteur de cette vue plein
cadre. Le banc à 36 mm ramène l'écart médian en périphérie de 174,42 à
2,13 px sans recalage central, et l'écart de gain apparié de −0,40 à
+0,06 EV. Qualification partielle : correctif moteur, cas de recadrage
et extension du corpus, dont les coins extrêmes, suivis par [#26](https://github.com/KimntexX/IPR/issues/26).
[Preuve de diagnostic](raw/p1-lens-0032-v001-20261130T101958Z.json)

**Correctif optique R6 Mark III, 30 novembre 2026.** Le binaire Windows
`ff7a8d3` reproduit bit à bit le rendu de l'essai à 36 mm et conserve
les pixels du neutre. La comparaison Lightroom confirme 2,13 px
d'écart médian en périphérie et +0,064 EV pour le gain relatif au
centre. Les tests du plan focal EXIF et du moteur des profils passent.
La comparaison complète de la série, les coins extrêmes et le
recadrage APS-C sur un RAW réel restent suivis par [#26](https://github.com/KimntexX/IPR/issues/26).
[Preuve v002](raw/p1-sensor-width-confirm-v002-20261130T113644Z.json)

Rendu initial : travaux intégrés dans `dev`, avec des investigations historiques sur `patch_raw_opening` ;
[19 RAW, 46 TIFF présents audités, 19 références LR As Shot](analyses/analyse-base-colorimetrique.md#31-référence-9421-as-shot-conforme-et-reprise--14-octobre-2026).
Les premiers essais Couleur du 13 octobre sur `patch_color` sont historiques ; leurs états alors non fusionnés ne décrivent pas le modèle livré et validé ensuite dans `dev`.

Mesures transversales du 17 octobre : [performance d’ouverture et navigation](analyses/analyse-performance-ouverture.md).
Trois RAW, deux campagnes JSON ; découverte de profils coûteuse sans sélection
persistée, cache de pixels 256 Mio trop petit pour les entrées mesurées.
Le diagnostic est suivi d’une intégration dans `dev` du contrôleur mémoire
([ADR-0015](../decisions/ADR-0015-controle-memoire-et-prechargement.md)) :
26/26 tests natifs, préchargement suivant/précédent, seuil global 80/75 %.
Pic RSS, latence réelle du mode adaptatif et validation Linux/macOS restent ouverts.

Étude Couleur du 13 octobre : [comparaison A1/A2/B](analyses/analyse-couleur.md#étude-comparative-des-modèles--13-octobre-2026),
392 états diagnostiques sur sept RAW. Le premier jet A1/A2 est ensuite intégré
localement à la demande de l'utilisateur, avec 7/7 tests natifs ciblés réussis.
Validation visuelle et nouvelle campagne encore attendues ; les courbes et
JSON de l'étude décrivent l'état antérieur (master sRGB), pas les nouveaux exports.

| Fonction | Statut | Preuve / source historique | Prochaine action |
| --- | --- | --- | --- |
| Base colorimétrique à l'ouverture | Camera Neutral accepté visuellement ; calibration demandée par défaut à la première ouverture, choix restauré depuis le sidecar ; application effective selon catalogue modèle/profil/mode ; **validé pour l'alpha par l'utilisateur (1er novembre 2026)** : aucune différence visuelle visible ; fidélité/parité LR non mesurées. **15 novembre 2026** : noir automatique des DCP (`DefaultBlackRender`) livré en `v0.8.134-beta`, voile des CR2 du 60D corrigé et validé visuellement par l'utilisateur ; raccord des noirs de nuit élargi en `v0.8.143-beta`, validé visuellement, plus sombre que Lightroom sur les scènes de nuit ([issue #38](https://github.com/KimntexX/IPR/issues/38)). **Puis, sur `patch_color` (non livré, à valider visuellement)** : noir adapté à la scène, 0,005 × min(1, √(médiane Y / 0,035)), nuits proches de Lightroom, scènes de jour inchangées ([§58](analyses/analyse-base-colorimetrique.md#58-noir-automatique-adapté-à-la-scène--étude-15-novembre-2026-nuit), [preuve](raw/adaptive-auto-black-eos60d-v001-20261115T213746Z.json)). Adobe Standard retiré d'IPR en `v0.8.143-beta`, décision de l'utilisateur, jusqu'aux profils propres de la stable ([issue #39](https://github.com/KimntexX/IPR/issues/39)). **4 décembre 2026** : styles d'IPR Neutral, Standard et Vivid du 60D et du R6 Mark III livrés dans `dev` (`7fb1c4c`), **acceptés par l'utilisateur**, construits sans donnée Adobe ; Camera Neutral d'Adobe reste prioritaire s'il est installé ([analyse](analyses/analyse-profils-ipr.md)) | [Rapport unique](analyses/analyse-base-colorimetrique.md), §24–26 : cinq RAW exacts calibrés ; comparaison finale de onze paires, Neutral plus proche sur les cinq scènes comparables ; 17/18 CTest WSL (JPEG 9933 en échec), 76 + 12 tests Python ; preuves Windows et packaging décrits dans le rapport. §56 : [noir automatique](raw/default-black-render-eos60d-v001-20261115T140116Z.json) et [scènes de nuit](raw/dark-black-render-variants-v001-20261115T181709Z.json) ; §57 : retrait d'Adobe Standard. | Contrôler la restauration du choix DCP/calibration ; vérifier état exact des exports, optique et résidus 9421/9950 ; Standard, JPEG 9933 et généralisation après audit ; charte physique. |
| Exposition (EV) | Parité Lightroom mesurée le 30 octobre 2026 sur 28 scènes de −2 à +2 EV : 0,6 % de l'effet LR inexpliqué, amplitude IPR/LR 1,00 ; **validé par l'utilisateur (31 octobre 2026)** : en négatif, IPR assombrit plus que LR, visible surtout à partir de −3 EV, accepté comme choix technique | [parité IPR/LR](raw/etude-validation-ipr-v001-20261030T141855Z.json) (`tests/study_validation_ipr.py`) ; [campagne complète Camera Neutral](analyses/analyse-validation-lumieres-base-2026-10-02.md#campagne-complete-lumieres--nouveaux-neutres-9-octobre-2026) | Parité non mesurée au-delà de ±2 EV. Suivi : [issue #11](https://github.com/KimntexX/IPR/issues/11). |
| Noirs et ombres | Ombres corrigées : état actuel accepté visuellement par l'utilisateur le 10 octobre ; curseur Noirs **validé par l'utilisateur (1er novembre 2026)** ; tests synthétiques/export réussis | [version figée](analyses/analyse-validation-lumieres-base-2026-10-02.md#version-figee-apres-validation-visuelle--10-octobre-2026) ; gain ≤×4 et ordre tonal préservé ; aucune parité LR universelle annoncée | Étendre aux autres boîtiers/objectifs ; comparer les nouvelles campagnes ; Noirs reste séparé. |
| Blancs et hautes lumières | HL corrigées : état actuel accepté visuellement par l'utilisateur le 10 octobre ; curseur Blancs **validé par l'utilisateur (1er novembre 2026)** ; tests RGB/export réussis | [version figée](analyses/analyse-validation-lumieres-base-2026-10-02.md#version-figee-apres-validation-visuelle--10-octobre-2026) ; marge fondée sur maxRGB ; aucune parité LR universelle annoncée | Évolutions possibles après tests d'autres boîtiers/objectifs ; Blancs inchangé et à traiter séparément. |
| Contraste | Loi réajustée le 31 octobre 2026 sur 28 scènes (plage 24 EV, pivot 0,225, force croissante vers +100) ; **contrôle visuel de l'utilisateur (31 octobre 2026)** : écarts faibles, variation plus forte que LR sur les images très lumineuses acceptée comme choix technique | [parité avant](raw/etude-validation-ipr-v001-20261030T141855Z.json) 24,2 % de l'effet LR inexpliqué (amplitude 1,14) ; [candidat écarté](raw/etude-validation-ipr-v002-20261030T214413Z.json) 12,4 % (amplitude 0,88) ; [loi retenue](raw/etude-validation-ipr-v003-20261030T223058Z.json) 12,1 %, médiane 8,9 %, amplitude 0,98–1,03 | Le pivot de Lightroom est propre à chaque image (−1,3 à −3,2 EV en sortie) ; aucune statistique simple ne l'explique encore. Les scènes à pivot haut (6V1A9940, 6V1A0007) restent les plus éloignées. Suivi : [issue #12](https://github.com/KimntexX/IPR/issues/12). |
| Température | Validé ; parité Lightroom remesurée le 30 octobre 2026 sur 28 scènes de 2800 à 10000 K : 2,0 % de l'effet LR inexpliqué, amplitude 0,98 (0,95 à 2800 K) ; **validé par l'utilisateur pour l'alpha (31 octobre 2026)** : légère différence dans les bleus extrêmes (2000 K), non choquante | [analyse température](analyses/analyse-temperature-2026-10-02.md) ; [parité IPR/LR](raw/etude-validation-ipr-v001-20261030T141855Z.json) | Revoir les bleus extrêmes (2000 K) plus tard. Suivi : [issue #10](https://github.com/KimntexX/IPR/issues/10). |
| Nuance | Validé ; parité Lightroom remesurée le 30 octobre 2026 sur 28 scènes de −100 à +100 : 1,1 % de l'effet LR inexpliqué, amplitude 0,98 ; **contrôle visuel de l'utilisateur (31 octobre 2026)** : aucune différence notable avec LR | [analyse nuance](analyses/analyse-nuance-2026-10-02.md) ; [parité IPR/LR](raw/etude-validation-ipr-v001-20261030T141855Z.json) | Ajouter des gris neutres et carnations. |
| Balance des blancs Auto | Ajoutée le 29 décembre 2026 : bouton Auto du groupe Couleur, estimation ponctuelle sur le signal capteur du RAW (zones neutres, pixels écrêtés et sombres écartés), inversion du modèle de balance du rendu, écrite dans les curseurs de température et de nuance (une étape d'historique) ; sans zone neutre, balance de prise de vue conservée et message. Remplace la case « Balance des blancs automatique » (balance de LibRaw au décodage), retirée ; les compagnons qui l'activaient se rouvrent avec la balance du boîtier | `autoWhiteBalanceTests` (inversion à 1 mired et 1 de nuance près, couleurs et écrêtage ignorés, refus), `editorRawDevelopmentTests` (bouton, historique, annulation, scène sans gris), `settingsQmlTests`, `sidecarTests` (lecture des anciennes recettes) | **En attente de l'essai de l'utilisateur** sur ses RAW (lumière du jour, tungstène, scènes de nuit). |
| Vibrance / saturation | **Validé par l'utilisateur (22 octobre 2026)**, réserve sur les grands ciels bleus saturés à +100 | [rapport Couleur](analyses/analyse-couleur.md#rotation-de-teinte-de-la-vibrance--22-octobre-2026) : 49 scènes, campagnes v004 (saturation) et v008 (vibrance), 637 états chacune, aucune exclusion ; écart ≤ 0,031 jusqu'à +50 et à toutes les valeurs négatives, 0,143 sur les couleurs peu saturées à +100 | Ciels saturés (6V1A9141) repris en bêta avec les calques et la détection de forme. |
| Texture | **Validé par l'utilisateur (25 octobre 2026)**, livré en `v0.1.45-alpha` | [rapport Effets](analyses/analyse-effets.md#effets-20261024-texture) : réponse de Lightroom par échelle reproduite à ±0,02 de 1 à 16 pixels à toutes les valeurs | Peau, bruit et feuillage. |
| Clarté | **Validé par l'utilisateur (25 octobre 2026) avec réserve**, livré en `v0.1.45-alpha` | [rapport Effets](analyses/analyse-effets.md#effets-20261024-clarte) : contraste local de Lightroom suivi échelle par échelle ; composante tonale adaptée à chaque scène non reproduite (§6, pistes closes §6 ter et quater) | Halos sur contre-jour. |
| Correction du voile | **Validé par l'utilisateur (25 octobre 2026) avec réserves**, livré en `v0.1.45-alpha` | [rapport Effets](analyses/analyse-effets.md) §7 à 10 quinquies : onze scènes ; luminance inexpliquée 0,05 à 0,09 en négatif, 0,22 à 0,27 en positif ; adaptation de Lightroom à chaque scène non modélisée | Scènes sans voile (faux positifs), scènes nocturnes. |
| Mélangeur HSL | Tables de réponse Lightroom (22 octobre 2026) ; couleurs jugées proches de LR par l'utilisateur, vibrance à 0 ; magenta décalé de −10° à sa demande ; **validé par l'utilisateur (1er novembre 2026)** | [rapport mélangeur](analyses/analyse-color-mixer.md) : 2 808 états, sept bandes sous 3° de rotation et 0,03 de saturation ; réglages combinés 0,4° à 2,7° | Revue du magenta ; curseurs voisins réglés en sens opposé (LR les applique vraisemblablement l'un après l'autre). |
| Color grading | Recalé sur Lightroom (25–26 octobre 2026), fusion, balance, luminance et roue Global comprises ; **validé par l'utilisateur (26 octobre 2026)** | [rapport grading](analyses/analyse-grading.md) : 28 scènes ; part de l'effet LR inexpliquée 0,075 / 0,071 / 0,129 (ombres / tons moyens / hautes lumières, ancien grading 14,7 / 0,76 / 0,99), 0,076 sur 228 états fusion/balance, 0,017 sur 342 états luminance/Global | Hautes lumières à fusion 0 (0,47) ; écart des neutres dans les tons clairs ; deux zones opposées qui se chevauchent. |
| Couleur du point | **Calée sur Lightroom et validée par l'utilisateur (28 octobre 2026)**, livrée en `v0.1.58-alpha` ; teinte gardée telle qu'IPR la rend, à la demande de l'utilisateur | [rapport Couleur du point](analyses/analyse-couleur-point.md) : 1 848 exports, TSV du ProPhoto linéaire ; IPR/LR poolé gamme 0,06, saturation 0,07, luminance 0,10, teinte 0,12 | Variance positive trop forte (×1,22–1,26) à étudier ; réponses mesurées sur une source. |
| Courbes | **Calées sur Lightroom et validées par l'utilisateur (28 octobre 2026)**, livrées en `v0.1.59-alpha` ; extrémités déplaçables | [rapport Courbes](analyses/analyse-courbes.md) : 1 008 exports ; spline naturelle sur ProPhoto encodé sRGB, par canal ; IPR/LR 2,9 % (RVB) et 2,6 % (canaux) non expliqués, amplitude 1,00 | Ordre RVB puis canal et interaction avec les autres réglages non mesurés. |
| Grain / flou | Grain **conforme à Lightroom** (taille 25, rugosité 50), validé le 25 octobre 2026 ; flou propre à IPR **validé tel quel par l'utilisateur (1er novembre 2026)** | [rapport Effets](analyses/analyse-effets.md#effets-20261024-grain) | Décider des curseurs Taille et Rugosité de Lightroom ; cible et non-régression du flou. |
| Réduction de bruit | Luminance : parité mesurée le 31 octobre 2026 (28 scènes, 10 états, chemins actuel et signal caméra) ; IPR retire moins de bruit que Lightroom à réglage égal et garde plus de détail fin, **réponse conservée comme choix technique (utilisateur, 31 octobre 2026)**. Couleur : nouveau traitement après les tons dans les deux modes (médian, filtre guidé, couleur relative à la luminance) ; taches de couleur au niveau de Lightroom (0,21 contre 0,25 à 25), bruit de teinte presque retiré (0,03 contre 0,50), couleur des contours au niveau de Lightroom en médiane (0,68 contre 0,67–0,83) ; **approuvé par l'utilisateur dans l'état avec réserve (31 octobre 2026)** : 7Y6A7599 (ISO 32 000) reste en dessous de Lightroom | [parité initiale](raw/etude-validation-bruit-v001-20261031T122448Z.json) ; candidats couleur v002 à v004 ; [couleur retenue](raw/etude-validation-bruit-v005-20261031T212814Z.json) (`tests/study_validation_noise.py`) | Améliorer les images très bruitées en bêta ; placement de la couleur après les tons confirmé par l'étude de Codex (1er novembre 2026, 28 scènes) : il conserve le mieux la luminosité ; avant le profil seul n'est pas meilleur en général, l'hybride réduit les taches dans les noirs profonds mais assombrit (≈ 2 % en médiane) et cumule deux filtres. Le développement signé reste la cible. Suivi : [issue #14](https://github.com/KimntexX/IPR/issues/14) (algorithme proposé : [#6](https://github.com/KimntexX/IPR/issues/6)). |
| Débruitage neuronal CFA (bêta-1) | Intégration locale, 11 novembre 2026 : autorisation seule en préférences ; activation par photo à 50 ; luminance classique conservée mais non appliquée sous IA ; recette seulement après confirmation. R6 III ISO 4000 : copier/coller, historique et retour exact à l’original affiché ; 60D refusé sans force IA enregistrée. | [Preuve](raw/neural-per-photo-controls-v002-20261111T144424Z.json) ; [contrat](../../src/neural/README.md). | **Livré en bêta-1 `v0.8.128-beta` (12 novembre 2026), validé par l'utilisateur sur R6 III avec DirectML** : modèle final 150 000 pas, au moins +0,5 dB médian sur VST + BM3D par bande ISO, en avance sur BM3D sur les 62 entrées de bruit réel ([analyse](analyses/analyse-restauration-neuronale.md)). **15 novembre 2026** : boîtiers non qualifiés ouverts avec une loi de bruit estimée sur la photo, signalée dans le panneau Bruit ([rapport de bruit](analyses/analyse-bruit.md)), validé dans son principe par l'utilisateur ; modèle chargé depuis un dossier accentué. Restent : qualité sur les boîtiers non qualifiés, coût CPU, CUDA et Core ML, paquets Linux/macOS sans ONNX Runtime, BdB automatique refusée. Suivi : [issue #32](https://github.com/KimntexX/IPR/issues/32). |
| Netteté / couplage bruit-netteté | Parité Lightroom mesurée le 31 octobre 2026 sur 28 scènes et 15 états ; **conservée dans l'état par l'utilisateur (31 octobre 2026)** : IPR suit le Détail 0 de Lightroom (détail fin ×1,42 contre ×1,57, grain ×1,55 contre ×1,63 à gain 75) ; le Détail de Lightroom (25 par défaut) accentue l'échelle la plus fine et le grain (×4,6 à gain 75), sans équivalent dans IPR | [parité IPR/LR](raw/etude-validation-nettete-v001-20261031T123556Z.json) (`tests/study_validation_sharpening.py`) ; [stratégie d'implémentation](../architecture/denoising-sharpening.md) | Aperçu : rayon ramené à l'échelle de l'image (audit C-01), l'aperçu montre désormais la netteté de l'export ; **validé dans l'état par l'utilisateur (1er novembre 2026)**. Affinage prévu en bêta avec les réseaux de neurones (seuls ou avec une mise à jour de l'algorithme) ; le masquage d'IPR retire plus de texture que celui de Lightroom. **15 novembre 2026, validée visuellement par l'utilisateur, livrée en `v0.8.139-beta`** : recalibrée sur le Détail 25 par défaut de Lightroom (4 RAW × 6 gains, contours) : masque flou de la luminance encodée, gaussienne 0,7 × rayon, gain 1,9 (valeur/50)^1,5, dépassement freiné dans 30 % de l'amplitude locale ; protection du grain gardée à masquage 0 (choix de l'utilisateur). Piqué fin à 100 : 53–58 % de Lightroom avant, 91–108 % après (photo bruitée : 30 % → 55 %) ([preuve](raw/sharpening-lightroom-calibration-v001-20261115T153736Z.json)). **15 novembre 2026 (soir), validés visuellement par l'utilisateur, livrés en `v0.8.143-beta`** : rayon et masquage recalibrés sur les facteurs Lightroom de l'étude du 31 octobre (28 scènes) : à gain 75, détail fin rayon 0,5 / 1,5 / 2 / 3 = 2,00 / 2,24 / 2,19 / 1,95 (LR 2,33 / 2,65 / 2,38 / 2,00 ; avant 1,01 / 2,97 / 3,30 / 3,66), masquage 25 / 50 / 75 = 2,12 / 1,76 / 1,45 (LR 2,48 / 2,13 / 1,68 ; avant 1,70 / 1,23 / 1,04), grain sous masquage identique ([preuve](raw/sharpening-radius-masking-calibration-v001-20261115T182159Z.json)). L'effet reste environ 10 % sous celui de Lightroom au rayon 1 (détail fin 2,40 contre 2,69 à gain 75). Suivi : [issue #13](https://github.com/KimntexX/IPR/issues/13). |
| Sidecar `.ipr` / retouche DCP et optique | Format courant 17 (7 décembre 2026) ; anciennes versions lues et converties ; tests Windows réussis | [ADR-0006](../decisions/ADR-0006-restauration-raw-et-retouche-profil.md) et [contrat optique](../camera-profile-engine.md#persistance-et-commandes-optiques-9-octobre-2026) : DCP/LCP/calibration/WB avant décodage, SHA-256, lecture v1–v9, options objectif/CA indépendantes, cache, sauvegarde atomique et restauration pixel-identique synthétique | Comparaison avant/après **validée par l'utilisateur (1er novembre 2026)** ; zoom amélioré, non prioritaire (aperçu adaptatif). Reste : déplacement d'une photo avec son `.ipr` vers un autre dossier, permissions. Les anciennes versions du format restent lues et converties (**décision de l'utilisateur du 1er novembre 2026** : pas de rupture des fichiers utilisateur). |
| Correction objectif / aberration chromatique | Commandes indépendantes intégrées ; tests synthétiques réussis ; validées dans l'état par l'utilisateur le 30 octobre 2026, **puis corrigées** dans `dev` : le modèle du profil travaille en unités de focale ; mesuré sur un 60D, **correction vérifiée par l'utilisateur le 5 novembre 2026** ; comparaison à un export Lightroom et mesure en plein format restantes ([issue #26](https://github.com/KimntexX/IPR/issues/26), [analyse](analyses/analyse-panorama.md#un-défaut-de-la-correction-dobjectif-révélé-en-chemin)). **15 novembre 2026, `v0.8.143-beta`** : les entrées des profils LCP d'Adobe étaient lues avec focale, ouverture et distance nulles ; lecture et choix de l'entrée corrigés, vignetage de `_MG_7597` (60D) à moins de 0,004 EV de Lightroom par couronne, sur une seule photo au vignetage faible ([§57](analyses/analyse-base-colorimetrique.md#57-profils-dobjectif-lcp-et-retrait-dadobe-standard--15-novembre-2026), [preuve](raw/lens-vignetting-lcp-eos60d-v001-20261115T203924Z.json)) ; **puis, sur `patch_color` (non livré)** : distance de mise au point Canon lue dans les makernotes, entrée LCP choisie à cette distance, photos mises au point à l'infini inchangées ([§57](analyses/analyse-base-colorimetrique.md#distance-de-mise-au-point-des-canon--15-novembre-2026-patch_color)) | `cameraProfileEngineTests` : neutralité avec deux options désactivées, CA seule, géométrie/vignettage seuls et compatibilité LCP ; `editorRawDevelopmentTests` : cache, redémarrage, ressources modifiées/manquantes ; `settingsQmlTests` : présence des commandes | Évolution future demandée : réglage avancé de l'intensité (distorsion, vignettage, aberrations). CA latérale seulement avec modèle LCP ; franges longitudinales non traitées. |
| Application de réglages par lot | Reprise le 26 octobre 2026 : en tâche de fond ; une balance des blancs « telle quelle » reste celle de chaque cible (lue dans ses métadonnées, environ 2 ms par RAW, même valeur que le développement), une balance personnalisée est copiée ; développement RAW et annotations de la cible conservés ; échecs nommés dans le statut. Copier/coller suit la même règle | `editorBatchTests` : cibles, annotations, image ouverte, échec d'écriture nommé, balance telle quelle et personnalisée, collage | **Fonctionnement validé par l'utilisateur (1er novembre 2026)** sur un dossier de RAW (reproduit aussi sur trois CR3) ; le bouton du ruban était passé inaperçu : la commande est dans le menu du clic droit et le menu Édition, et une cible sans `.ipr` garde le développement RAW qu'elle a à l'ouverture ; **nouvel emplacement validé par l'utilisateur (1er novembre 2026)**. Suivi : [issue #15](https://github.com/KimntexX/IPR/issues/15). |
| Export par lot | Implémenté le 26 octobre 2026 : « Exporter la sélection » (section Export) ; chaque image avec sa propre recette, en pleine résolution, l'une après l'autre sous le contrôle mémoire ; noms uniques `nom-IPR.ext` sans jamais remplacer un fichier ; progression, annulation entre deux images, échecs nommés | `editorBatchTests` : trois images exportées avec leur recette, fichier existant conservé, annulation | **Testé et validé par l'utilisateur le 30 octobre 2026.** Temps et mémoire non mesurés. |
| Envoi vers un drive (drive-photo) | Fusionné dans `dev` le 8 décembre 2026 : JPEG avec les retouches, envoyé dans les dossiers cochés du drive choisi, une photo ou la sélection. Commandes regroupées dans **Édition → Drives** le 10 décembre 2026 (`v0.9.200-beta`) : plusieurs drives, ajout depuis la fenêtre Drives, **Ouvrir depuis un drive…** grisé | `exportDestinationsTests` : faux serveur (jeton refusé, portée, dossiers inscriptibles, envoi multipart et SHA-256, taille, annulation, coupure, `Retry-After`, réponse mal formée, délai, protocole et authentification déclarés) ; `uiPreferencesQmlTests` : menu et fenêtre Drives | Envoi simple et par lot **confirmé sur l'API déployée** ; envoi vers plusieurs dossiers et coffre de macOS et Linux non vérifiés. Suivi : [issue #81](https://github.com/KimntexX/IPR/issues/81). |
| Voir sans un réglage (appui long) | Maintenir le clic sur le nom d'un curseur de Réglages ou d'une valeur de masque montre la photo sans ce réglage ; **Opacité** retire tout le masque. Recette, historique, compagnon et export inchangés. Fusionné à la demande de l'utilisateur (`v0.9.197-beta`, 10 décembre 2026) | `adjustmentTableTests`, `editorHistoryTests`, `editorMasksTests`, `editorDetailTests`, `settingsQmlTests` | Courbes, mélangeur et roues de grading non concernés. |
| Dossiers synchronisés | Préparé le 10 décembre 2026 (`patch_storage_sources`) : un fichier resté en ligne (OneDrive, Dropbox, Google Drive, iCloud) n'est lu ni pour sa vignette ni pour un préchargement ; l'ouvrir le télécharge | `storageLocationTests`, `prefetcherTests` : fichier marqué hors ligne sous Windows | Aucun essai avec un vrai client de synchronisation ni sur macOS ; partages réseau non qualifiés. Suivi : [issue #80](https://github.com/KimntexX/IPR/issues/80), [architecture](../architecture/drives-et-sources.md). |
| Export DNG / Lightroom | **Lu par Lightroom (utilisateur, 31 octobre 2026)** après l'écriture de `NewSubfileType` 0, vérifiée par `imageExportTests`. **Photoshop (Camera Raw) et DxO PhotoLab non vérifiés** : licences expirées | [diagnostic DNG](analyses/diagnostic-export-dng-lightroom-2026-10-03.md) ; matrice et illuminant corrigés, ICC linéaire | Photoshop : même moteur Camera Raw que Lightroom, comportement attendu identique mais non constaté. DxO : n'ouvre un DNG tiers que si le boîtier d'origine est pris en charge, identifié par la marque et le modèle ; le DNG d'IPR déclare « IPR / Rendered Linear DNG » et serait probablement refusé. Piste : écrire la marque et le modèle du boîtier en gardant `UniqueCameraModel` à IPR (variantes de test A/B préparées). Suivi : [issue #9](https://github.com/KimntexX/IPR/issues/9). |
| Sections de réglages / export | Tests automatisés réussis | `settingsQmlTests` : 10 sections dont Développement RAW / Profil, clavier, conservation des valeurs et largeurs contraintes | Vérifier confort, résolutions/DPI Windows et lisibilité du statut de calibration. |
| Dialogue d'export / noms uniques | Tests automatisés réussis sous WSL et export natif Windows | `settingsQmlTests` : filtre, suffixe, format accepté et propositions -2/-3/-4 dans la dernière destination choisie, différente du dossier source ; `imageExportTests` : JPEG/PNG/TIFF/DNG, noms uniques et octets existants préservés ; verrou du temporaire Windows reproduit puis corrigé, test isolé dans cyan réussi | Confirmer visuellement les quatre types et les noms proposés dans le dialogue natif Windows, y compris après changement de dossier. |
| Préférences globales d’IHM | Recette automatisée ; panneau réorganisé (Apparence, Interface, RAW avancé, langue, infobulles, raccourcis), **contrôlé par l'utilisateur** et livré en `v0.9.168-beta` (3 décembre 2026) | `uiPreferencesTests` et `uiPreferencesQmlTests` ; [contrat INI](../architecture/ui-preferences.md) | Vérifier redémarrage, fenêtres maximisées, multi-écrans/DPI et visibilité des panneaux. |
| Ruban / actualisation du dossier | Le dossier ouvert est surveillé : ajout, suppression et renommage hors d'IPR apparaissent dans le ruban sans perdre sa position ; une image supprimée quitte la sélection ; la disparition de l'image ouverte est signalée. **Validé par l'utilisateur (1er novembre 2026)**. Filtre par étoiles, étiquettes de couleur et marque, l'image ouverte restant visible : fusionné avec l'accord de l'utilisateur en `v0.9.187-beta` (6 décembre 2026) ; les notes des fichiers XMP ne sont pas lues ([issue #79](https://github.com/KimntexX/IPR/issues/79)) | `folderRefreshTests`, `imageFilterTests` | Dossier supprimé puis recréé non suivi. Suivi clos : [issue #16](https://github.com/KimntexX/IPR/issues/16). |
| Zoom / navigation dans l'aperçu | Tests automatisés réussis sous Windows et WSL ; recette visuelle Windows à compléter | `imageViewportQmlTests` et chargement de la fenêtre via `uiPreferencesQmlTests` ; [contrat de zoom](../specifications/zoom-image.md) ; build Windows et suite complète 13 CTest / 39 Python réussis | **Retour utilisateur du 30 octobre 2026 : correct jusqu'à 100 %, insuffisant au-delà** (ni performant ni pratique). Le zoom agrandit le proxy 2048 px au lieu du RAW pleine résolution : chantier « aperçu adaptatif » (zone visible rendue en pleine résolution, proxy adapté aux ressources). Vérifier ensuite portrait/paysage, clavier, pavé tactile et DPI Windows. **12 novembre 2026 (bêta-1)** : au-delà de l'aperçu, rendu pleine résolution de toute l'image par le chemin de l'export, 100 % = pixels du fichier ([contrat](../specifications/zoom-image.md#pleine-résolution-au-zoom--12-novembre-2026-bêta-1), `editorDetailTests`, `imageViewportQmlTests`) ; recette visuelle de l'utilisateur à faire. |
| Affichage selon le profil ICC de l’écran | **Validé en partie** (`patch_display_icc`, 28 décembre 2026) : conversion vérifiée par tests sur profils synthétiques (sRGB au bit près, Display P3 comparé à Qt, Adobe RGB, courbe en table), histogramme resté en sRGB, rendu relancé au changement de profil ; démarrage Windows avec la lecture réelle du profil | `displayColorTests`, `renderJobsTests`, `uiPreferencesQmlTests` (onglet Écran) ; [gestion des couleurs](../architecture/gestion-couleurs-affichage.md) | Patchs mesurés sur l’écran de l’utilisateur, deux écrans, profil à tables réel, macOS et Linux sur un vrai bureau ([issue #94](https://github.com/KimntexX/IPR/issues/94)). |
| Comparaison origine / actuel | Recette automatisée Windows et WSL ; recette visuelle à compléter | `imageViewportQmlTests` : capture des deux côtés, géométrie commune, séparation mobile, raccourci, transparence ; `imageExportTests` : neutralité, stabilité, sidecar, reset et libération ; [contrat](../specifications/zoom-image.md) | Vérifier confort sur photos réelles et DPI Windows. Origine = source décodée/profilée avant réglages, pas RAW brut ou JPEG intégré ; référence renouvelée au redécodage de WB automatique. |
| Build Windows / sélection de tests | Build et sélection vérifiés sous Windows | [contrat de build](../architecture/tests-cibles-et-build-windows.md) : build Release, 11 CTest natifs + 13 Python réussis au bootstrap ; modification du seul comparateur : sa seule suite Python (13 tests) réussie ; second plan sans changement vide | Maintenir la cartographie en ajoutant une fonction ; suite complète pour bootstrap, changements transversaux et CI GitHub. Packaging et installation vierge restent à valider. |
| Windows autonome | ZIP et installateur : construction, lancement et cycle installation/désinstallation vérifiés en CI pour v0.1.92-alpha ; **installation et premier lancement réussis par l'utilisateur sur une machine virtuelle Windows vierge (10 décembre 2026)** | [contrat de packaging](../architecture/build-windows-standalone.md), [CI production](https://github.com/KimntexX/IPR/actions/runs/41347235082) ; contenu public sans DCP/LCP privés | Recette manuelle Windows 10/11 sans SDK : RAW, export, permissions, DPI, GPU, profils personnels et mise à niveau entre versions différentes. La CI ne remplace pas cette recette. Restent la mise à niveau, la désinstallation, le compte standard et le chemin avec accents ([issue #33](https://github.com/KimntexX/IPR/issues/33)). |
| Linux : Flatpak et AppImage | **Validé en partie** (dans `dev`, 10 décembre 2026) : AppImage construite depuis le paquet autonome Ubuntu 24.04 vérifié, outils épinglés par SHA-256 ; démarrage sans écran dans des conteneurs Fedora 43, Debian 13, Ubuntu 24.04 et Arch. Flatpak construit sur le runtime KDE 6.10, installé et démarré, publié avec chaque release depuis le 11 décembre 2026 (job `flatpak` de `release.yml`, même script que le contrôle). Paquets .deb, .rpm et Arch retirés | `test_linux_appimage`, `test_linux_flatpak`, `test_release_github` ; workflow `linux-packages.yml` à chaque push sur `dev` | Vrai bureau des trois familles (Wayland et X11), CR2 et CR3 ouverts et exportés, supports amovibles depuis le Flatpak, jeton gardé par GNOME Keyring et KWallet. L'AppImage demande glibc 2.39 : RHEL 9 et Debian 12 passent par le Flatpak ([issue #88](https://github.com/KimntexX/IPR/issues/88)). |
| macOS autonome (arm64 ; Intel retiré le 14 décembre 2026) | **Non validé sur un Mac** : deux défauts du déploiement corrigés (en-têtes `otool` des binaires universels, bibliothèques `@rpath` de Homebrew) ; paquets construits et démarrés en CI, publiés avec chaque release et présentés comme expérimentaux (dans `dev`, 10 décembre 2026) | `test_delivery_policy` ; CI de production | Essai sur un Mac, signature et notarisation Apple ([issue #20](https://github.com/KimntexX/IPR/issues/20)). |
| Socle d'édition (B0) : tâches, recette CBOR, historique | **Validé en partie**, livré dans `v0.2.97-beta` : rendu identique à la référence (870/870), conversion de 50 `.ipr` réels, construction finale acceptée par l'utilisateur le 2 novembre 2026 ; actifs et contrats des panneaux non implémentés | [bilan B0.4](../architecture/socle-edition-b0.md#b04--bilan-2-novembre-2026), [parité](raw/b0-foundation-parity-v001-20261102T131536Z.json), [conversion](raw/b0-sidecar-conversion-v001-20261102T131357Z.json) | [Issue #21](https://github.com/KimntexX/IPR/issues/21) |
| Géométrie (B1) : orientation, recadrage, transformations | **Validé en partie** : campagne numérique dans les tolérances, parité 870/870 sur tout le corpus, validation visuelle de l'utilisateur le 2 novembre 2026 ; latence avec retouches et masque après transformation ouverts | [Analyse](analyses/analyse-geometrie.md), [audit](raw/b1-geometry-audit-v001-20261102T170514Z.json), [parité](raw/b1-geometry-neutral-parity-v001-20261102T170539Z.json) | [Issue #22](https://github.com/KimntexX/IPR/issues/22) |
| Masques (B2) : formes, cartes de valeurs, recette, commandes | **Validé en partie**, intégré à `dev` (`v0.5.110-beta`) : tests et mesures ; dégradés, pinceau, plage, superposition et réactivité validés à l'usage par l'utilisateur ; design du panneau à revoir | [Analyse](analyses/analyse-masques.md), [audit](raw/b2-masks-audit-v001-20261103T131500Z.json) | [Issue #24](https://github.com/KimntexX/IPR/issues/24) |
| Cônes des masques : triangle / trapèze | Rendu courant accepté visuellement le 13 novembre 2026 après correction `352ec21` ; publication et fusion dans `dev` autorisées. Qualification locale complète : 80 tests natifs et 355 Python réussis. | [Campagne initiale](raw/mask-cones-validation-v001-20261112T200452Z.json) ; [livraison](raw/mask-delivery-validation-v001-20261113T132439Z.json) ; [rapport](analyses/analyse-masques.md). | [Issue #24](https://github.com/KimntexX/IPR/issues/24) reste ouverte pour le groupe ; CI de livraison et tag à confirmer. |
| Ordre et parcours des masques | Tests automatisés réussis ; parcours hors géométrie acceptés par l’utilisateur le 13 novembre 2026 : clic droit/glissement, annulation, réouverture et export. Ordre de liste, rendu additif. | [Campagne](raw/mask-order-validation-v001-20261112T202454Z.json) ; [retour utilisateur](raw/mask-user-validation-v001-20261113T144707Z.json) ; [rapport](analyses/analyse-masques.md). | [Issue #24](https://github.com/KimntexX/IPR/issues/24) reste ouverte pour les défauts de géométrie et les limites du groupe. |
| Masques après changement de géométrie | Correctif intégré à `dev` (`97841ff`) : ancrage source, recette 13, cache caméra et aperçu rapide. 80 tests natifs et 355 Python passent. **Suivi/réactivité puis parcours poignées, annulation, réouverture et export acceptés visuellement le 13 novembre 2026.** | [Retour initial](raw/mask-user-validation-v001-20261113T144707Z.json) ; [qualification et mesures](raw/mask-geometry-following-v001-20261113T151522Z.json) ; [accord final et portée](analyses/analyse-masques.md). | CI de livraison encore en cours lors de la consignation ; tag en attente. Retouche B3 exclue. [Masques #24](https://github.com/KimntexX/IPR/issues/24), [géométrie #22](https://github.com/KimntexX/IPR/issues/22) restent ouverts pour leurs autres limites. |
| Diffusion du spot dans les cônes | Atténuation axiale linéaire et contours rectilignes : tests ciblés et qualification complète réussis ; rendu accepté visuellement le 13 novembre 2026 (`352ec21`), intégration dans `dev` autorisée. | [Campagne courante](raw/mask-linear-cone-validation-v001-20261113T125944Z.json) ; [premier essai](raw/mask-spot-validation-v001-20261112T213730Z.json) ; [rapport et portée de l’accord](analyses/analyse-masques.md). | [Issue #24](https://github.com/KimntexX/IPR/issues/24) ; CI de livraison et tag à confirmer. |
| Redressement d'après les lignes (B5, D1) | **Validé en partie**, intégré à `dev`, raccordé au panneau Géométrie : horizons justes à l'œil, faux positifs connus (fils électriques) ; sur 470 photos neuves de bâtiments, 134 perspectives proposées, justes à l'œil sauf une, mais lecture moins stable (95e centile jusqu'à 4,38°). [Analyse](analyses/analyse-detection.md), [issue 30](https://github.com/KimntexX/IPR/issues/30). | [analyse-detection.md](analyses/analyse-detection.md) | Jugement de l'utilisateur, stabilité sur les façades |
| Segmentation au clic (B5 D2) | **Banc local exploratoire**, `patch_detection` depuis `dev` `919186f` : SAM 2.1 tiny autorisé, témoins couleur/luminance, six photos de séances distinctes et trois contrôles synthétiques ; 11 tests du banc et 19 tests de sélection passent. Aucun entraînement ni raccordement IPR. | [Rapport](analyses/analyse-detection.md), [protocole](protocols/protocole-detection.md), [prévol](raw/b5-d2-preflight-v001-20261115T213314Z.json), [clics corrigés](raw/b5-click-natural-v002-20261115T213014Z.json) | Annotateur manuel local prêt (95 photos proposées, 75 développement / 20 réserve), 12 tests d’annotation et 13 du banc réussis, parcours Edge contrôlé ([guide](tools/annotateur-segmentation.md)). Sept références manuelles reçues et auditées le 16 novembre (six séances du 60D, développement uniquement) : comparaison exécutée, IoU médian SAM 0,962, mais personne entière limitée au vêtement et contours encore à relire ([campagne](raw/b5-human-annotations-v001-20261116T105608Z.json)). Étude suivante : un clic positif sur le visage porte la personne de 0,333 à 0,960 d’IoU ; une proposition de corps entier existe dès le premier clic mais est mal classée pour cette intention. Masque unique défavorable à l’arbre ; choix de propositions et clics +/− à privilégier ([preuve](raw/b5-click-refinement-v001-20261116T110831Z.json)). Prototype interactif local prêt : choix entre trois propositions, clics +/− et comparaison facultative, testé dans Edge avec le vrai modèle, sans toucher aux références ([guide](tools/prototype-selection-segmentation.md), [preuve](raw/b5-interactive-selection-v001-20261116T130141Z.json)). 17 essais utilisateur analysés sur six photos : quatre sélections de l’objet annoté donnent une IoU de 0,949 à 0,988 ; les 13 changements apparents de sujet ne sont pas notés comme échecs contre l’ancien objet. Cascade et bâtiments restent ambigus ; trois choix diffèrent de la proposition suggérée ([preuve](raw/b5-user-render-review-v001-20261116T132749Z.json)). Corpus d’apprentissage préparé : intention/catégorie, pinceaux pleine définition, import SAM en brouillon, relecture explicite, inventaire exhaustif par photo, export séparé par groupes ; sept références manuelles reprises en brouillon sans perte. Catalogue initial 55 / 20 / 20 photos, test sans import modèle ; cadre et raffinement disponibles dans l’assistant ([guide](tools/constituer-corpus-segmentation.md), [preuve](raw/b5-corpus-preparation-v001-20261116T143149Z.json)). Le 17 novembre, 495 RAW inventoriés et lot de calage de 24 RAW préparé : 275 instances IA à relire, jamais exportées comme références humaines ; 471 RAW restent non annotés. Catalogue 119 rendus / 118 prises identifiées, réserve de 20 intacte, variantes de même prise liées ([preuve](raw/b5-requested-preannotations-v001-20261117T143233Z.json)). Réaudit des 275 masques : 173 défauts importants, 32 reprises de bords, 44 globalement plausibles, 15 dépendances et 11 périmètres à confirmer ; 11 propositions révisées, aucune validation humaine ni propagation ([audit](raw/b5-full-mask-audit-v001-20261117T163237Z.json), [corrections](raw/b5-mask-audit-corrections-v001-20261117T164338Z.json)). Pilote de reprise sur 9440 : 23 prises et tapis révisés, quatre prises ajoutées, composition native conservée ; 31 objets actuels encore à relire, défauts restants signalés ([preuve](raw/b5-holds-mat-rework-v001-20261117T182552Z.json)). Contrôle utilisateur de 9440 repris : séparation 03/14, trous, étiquettes, bases 20/21 et jonction du tapis ; 33 objets sur la photo, 281 dans le lot, toujours brouillons IA ; contours 05/08 encore défectueux ([preuve](raw/b5-user-hold-corrections-v001-20261117T192029Z.json)). Contours 05/06/08 retracés après nouveau refus visuel, tapis inchangé ; propositions géométriques encore à confirmer humainement ([preuve](raw/b5-white-hold-contours-v001-20261117T192916Z.json)). Nouvelle proposition en forme de poignée à échancrure ouverte, après examen des JPEG boîtier ; contours et topologie non validés, reprise humaine prévue si refus ([preuve](raw/b5-handle-notch-rework-v002-20261117T194724Z.json)). Prise 08 reprise à partir du tracé 05 accepté par l’utilisateur ; nouvelle proposition IA encore à contrôler, exemples manuels et tapis inchangés ([preuve](raw/b5-hold08-user-guided-v001-20261117T203939Z.json)). Le 18 novembre, 29 références humaines de 9440 vérifiées et exportées (28 prises/volumes + tapis), quatre objets individuels encore non relus ; exemples groupés exclus, inventaire non exhaustif, une seule photo ([preuve](raw/b5-user-reviewed-9440-v001-20261118T122907Z.json)). Le 18 novembre, guidage de la grande bleue débloqué sans changer les pixels, 32 masques relus sur une seule photo ([preuve](raw/b5-guidance-repair-v001-20261118T131605Z.json)). Prévol apprentissage refusé : validation vide, un seul groupe train ([prévol](raw/b5-learning-readiness-v001-20261118T132000Z.json)). Diagnostic 256 mesures, médiane IoU native SAM 0,828 à un positif / 0,840 avec guides ; fragment de personne mal classé, aucune généralisation démontrée ([résultats](raw/b5-reviewed-diagnostic-v001-20261118T132448Z.json)). Premier complément de six photos proposé, puis lot convolutif fixé à 12 photos / 27 cibles (15 train, 12 validation). Candidat convolutif 1,77 M paramètres préparé, six tests techniques réussis, non entraîné ; contours finaux confiés à l’utilisateur ([guide](tools/constituer-corpus-segmentation.md#24-premier-lot-pour-le-candidat-convolutif--18-novembre-2026)). Le 19 novembre : 60 masques relus reçus, 59 retenus (47 train/8 prises, 12 validation/5 prises), chargeur natif-vers-512 contrôlé et boucle réelle de 32 pas terminée sans défaut technique ; qualité non validée, sorties mauvaises après ces seuls 32 pas ([résultat](raw/b5-conv-smoke-result-v001-20261119T125220Z.json)). Premier pilote CPU 2×1024 pas lancé (graines 1729/2718), témoins comparables à 512 calculés ; environnement CUDA séparé et essai complet GPU d’un pas fonctionnels, concordance stricte des gradients FP32 non validée ([suivi](analyses/analyse-detection.md)). Pilote terminé : IoU moyenne par photo CNN 0,364 / 0,092, combiné 0,344, SAM 0,915 sur 5 photos / 4 groupes ; checkpoints rejetés, guidage local et couverture incomplète des masques à revoir ([synthèse](raw/b5-conv-cpu-pilot-summary-v001-20261119T130701Z.json), [diagnostic](raw/b5-conv-cpu-pilot-diagnostic-v001-20261119T134647Z.json)). v002 global implémenté (2,18 M paramètres) : contrôle synthétique passé sur 2 graines, mais validation photo 0,116 / 0,158, sans gain validé ([synthèse v002](raw/b5-global-prompt-photo-summary-v001-20261119T175041Z.json)). Aucun modèle B5 de production ni généralisation qualifiée ; réserve intacte. Latences CPU hors IPR, sans qualification ONNX/DirectML. [Issue #30](https://github.com/KimntexX/IPR/issues/30). |
| Panorama (B8) : une rangée, verticale ou plusieurs rangées, raccords, tampon disque | **Validé en partie**, intégré à `dev` : assemblage sur les deux axes validé par l'utilisateur sur ses séries, tests synthétiques et série réelle de 14 photos mesurés ; remplissage accepté comme premier jet, avec des erreurs sur le sol et la végétation ([issue #27](https://github.com/KimntexX/IPR/issues/27)) ; vraie série verticale et plein format à mesurer ([issue #25](https://github.com/KimntexX/IPR/issues/25)) | [Analyse](analyses/analyse-panorama.md), [deux rangées](raw/b8-panorama-audit-v001-deux-rangees-20261104T082708Z.json) | Valider dans l'application |
| Retouche (B3) : effacer, corriger, tampon | **Validé en partie**, version de base dans `dev`. Correctif du suivi sur `patch_object_removal` (`3ecf58f`) : repère de création cible/source, poignées projetées, recette 14. Build/lancement, 80 tests natifs, 355 Python et rejeu ciblé export/réouverture réussis. **Suppression acceptée visuellement le 13 novembre 2026 ; publication de branche autorisée.** | [Analyse et portée de l’accord](analyses/analyse-retouche.md), [mesures initiales](raw/b3-retouch-audit-v001-20261105T113028Z.json), [qualification du correctif](raw/retouch-geometry-following-v001-20261113T162729Z.json) | [CI de branche verte](https://github.com/KimntexX/IPR/actions/runs/43465071052) ; correctif pas encore fusionné dans `dev`. Audit du 14 novembre : 60 cas synthétiques à deux résolutions, aucun changement hors couverture dans l’aperçu ; écart de détail mesuré sans validation visuelle supplémentaire. Tampon/correcteur : parcours jugé peu ergonomique par l’utilisateur le 15 novembre ; correction locale guidée (cible puis clic source, repères, Terminer), build et 4 suites ciblées réussis ([preuve](raw/retouch-guided-source-v001-20261115T171542Z.json)). **Tampon fonctionnel et ancré dans la géométrie accepté par l’utilisateur le 15 novembre après `2ece40a` ; ergonomie à améliorer.** **Correcteur également approuvé par l’utilisateur le 15 novembre.** **Parcours transversaux également acceptés le 15 novembre : sauvegarde/réouverture, historique, export visuel, combinaison masques/retouches après rotation et recadrage.** Le lot géométrie/parcours est validé à l’usage ; ergonomie à améliorer, reconstruction et qualification étendue des performances restent partielles. Les écarts numériques aperçu/export historiques ne valent pas identité de pixels. [Issue #28](https://github.com/KimntexX/IPR/issues/28). |
| Choix d'un objet au clic et sa retouche (B6) : masques et retouches à partir d'un objet | **Validé en partie**, essayé et accepté par l'utilisateur le 29 novembre : clics positifs et négatifs, proposition affichée sans effet avant « Valider », objet rangé dans `.ipr-data` (format 17), marge de la retouche ; clic sur un rectangle de synthèse à 0,996 d'IoU. Qualité du choix sur de vraies photos, seuil d'abstention et grille des cas de retouche à qualifier | [Analyse](analyses/analyse-detection.md) | [Issue #43](https://github.com/KimntexX/IPR/issues/43) |
| Empilement antibruit (B7) : recalage, tampon disque, fusion | **Validé en partie** : bruit à 1/√N sur une rafale de 42 vues et 34 vues lunaires, onglet Assembler validé par l'utilisateur sur une autre série ; DNG dans Lightroom, Photoshop et DxO, et turbulence à l'usage, à valider | [Analyse](analyses/analyse-empilement.md), [rafale](raw/b7-stack-audit-v001-20261102T225332Z.json), [Lune](raw/b7-stack-audit-v001-20261102T230314Z.json), [turbulence](raw/b7-stack-audit-v001-20261103T123739Z.json) | [Issue #23](https://github.com/KimntexX/IPR/issues/23) |
| Fusion HDR (B9) : expositions bracketées, recalage, fantômes, DNG flottant | **Validé en partie**, accepté pour la bêta par l'utilisateur le 18 novembre : calcul exact sur synthèse, sept séries réelles du 60D (expositions mesurées à 0,04 IL des EXIF, linéarité à ± 1,5 % hors scintillement, bruit des ombres à la cible) ; séries à fort contraste, main levée et sujet mobile, rejet des fantômes sous lumière scintillante, DNG dans Photoshop et DxO et exposition à l'ouverture à valider | [Rapport](../architecture/fusion-hdr.md), [ISO 400](raw/b9-hdr-audit-v001-60d-iso400-a-20261117T172643Z.json), [ISO 1600](raw/b9-hdr-audit-v001-60d-iso1600-20261117T173650Z.json) | [Issue #42](https://github.com/KimntexX/IPR/issues/42), [#40](https://github.com/KimntexX/IPR/issues/40) |
| Qualification du bruit d'un boîtier (assistant P2) | **À valider sur une séance indépendante** : assistant ouvert depuis le menu « Préférences », intégré à `dev` (2 décembre 2026). Le 3 décembre, l'éclairage inégal devient un avertissement (`bf48c7d`) : l'assistant qualifie le R6 Mark III à 6 400 ISO, lois à moins de 1 % du catalogue, et aucun ISO du 60D ([§477](analyses/analyse-bruit.md), [preuve](raw/noise-assistant-uneven-light-v001-20261203T181151Z.json)). Chaîne C++ testée sur des séances synthétiques de loi connue (pente et variance de lecture retrouvées à 8 % et 15 %), annulation, rapport relu par son schéma, profil local enregistré, exporté, désactivé et réimporté ; lecture vérifiée sur des CR3 du R6 Mark III et un CR2 du 60D. Restent une séance complète du R6 Mark III et du 60D selon le protocole, la comparaison avec la loi du catalogue et l'essai de l'interface par l'utilisateur | [Protocole](protocols/protocole-bruit.md#assistant-de-lapplication--2-décembre-2026) | [Issue #34](https://github.com/KimntexX/IPR/issues/34), [#35](https://github.com/KimntexX/IPR/issues/35) |

## Lecture des statuts et mesures

**B6, candidat `v0.9.153-beta` (29 novembre).** Parcours accepté pour la bêta
par l'utilisateur. IoU médiane de 0,902 au premier clic sur 25 objets
du lot de développement et parité C++ sur quatre cas synthétiques,
en CPU et DirectML. La grille hors écran B3/B6 sur le code livré vérifie
annulation, rotation, réouverture, export et perte d'actif. Sur le long
contour fin, le correcteur avec source automatique reste sans effet.
Le filtrage des propositions selon tous les clics reste à intégrer.
[Preuve du clic](raw/b6-beta-click-v002-20261128T122944Z.json) ·
[Preuve de la grille](raw/b6-retouch-grid-v001-20261129T124325Z.json) ·
[Suivi B6](https://github.com/KimntexX/IPR/issues/43)

Pour B5, l'état du détourage guidé est accepté pour la bêta le 28 novembre
2026, avec le modèle de Codex pour le geste. La parité entre PyTorch et ONNX
est vérifiée sur trois invites synthétiques. Le moteur unifié est intégré
dans IPR (`patch_detection_engine`) : « Affiner » passe par le modèle quand la
préférence l'autorise, format de recette 16. Sur les 32 gestes de
développement, le modèle corrige 13 % des erreurs du geste en médiane.
L'évaluation du seuil de 85 % de correction sur gestes réels est reportée à
la stable. Le 20 décembre 2026, l'utilisateur retient SAM 2.1 pour la v1 et
« Affiner » reçoit ses clics : sur les 14 références manuelles, la correction
nette passe de 22,97 % à 42,29 % au banc de Codex. Le parcours dans l'interface
attend le contrôle de l'utilisateur. [Décision et contrat](../architecture/detection-objets.md),
[résultats et périmètre](analyses/analyse-detection.md),
[issue 41](https://github.com/KimntexX/IPR/issues/41).

### Protocoles courants

Le [catalogue consolidé](protocols/README.md) propose une recette par groupe,
dont [Couleur](protocols/protocole-couleur.md), [Lumières](protocols/protocole-lumieres.md),
[Courbes](protocols/protocole-courbes.md), [Grading](protocols/protocole-grading.md)
et [Netteté](protocols/protocole-nettete.md), avec le
[socle commun](protocols/protocole-commun.md). Cette consolidation ne modifie
pas les verdicts historiques. Les [analyseurs natifs/JSON par groupe](tools/analyseurs-groupes.md)
sont disponibles ; charte, HDR, transitions, halos, géométrie et combinaisons
restent des recettes complémentaires.


**Corpus au 9 octobre :** les 423 TIFF Lightroom Adobe Standard ont été
[supprimés sur demande](../reports/storage/lightroom-cleanup-2026-10-09/README.md).
Les cinq références Camera Neutral, RAW et exports IPR restent disponibles.
Les verdicts ci-dessus sont historiques : régénérer les références Lightroom
Camera Neutral avant de relancer les campagnes concernées. Les mesures
conservées ne remplacent pas les pixels supprimés.

Les compteurs anciens cités dans les lignes historiques sont des exécutions
datées, pas le résultat de la suite actuelle. Au 8 octobre, le dernier passage
complet WSL est **17/18** (JPEG 9933) ; les **16/16 CTest Windows** disponibles
ont été relancés avec succès pendant la passe documentaire. Les sondes UNIX
ne sont pas incluses dans ce total Windows. Les tests Python d'analyse/sélection
sont **76/12**, avec **4 tests documentaires** supplémentaires. Voir les rapports de famille
pour les preuves, sans fusionner des jeux de tests différents.
Les [CSV et courbes](metrics/README.md) sont des vues dérivées : vitesse CPU,
progressivité d'un réglage et proximité Lightroom sont des axes distincts.

## Migration Rec.2020 — préparation du 15 octobre 2026

**Master porté localement ; qualification visuelle et multi-OS à compléter.**
Les tests automatisés et le rejeu des neutres sont détaillés au §46 du rapport
RAW/profils. Ils ne valident pas photographiquement tous les réglages. Voir le
[plan de port](../architecture/integration-rec2020.md) et la qualification
ajoutée au [protocole RAW/profils](protocols/protocole-raw-profils.md).
Gates : conversions/neutres, réglages de tous les groupes, cache/restauration,
sorties dont DNG, pleine résolution et performances natives, CI complète,
puis accord visuel utilisateur. Les verdicts historiques restent inchangés.

**Neutres calibrés, campagne du 15 octobre :** les 19 couples Camera Neutral /
As Shot passent l'audit et les exports IPR sont identiques au rejeu natif sur
la grille contrôlée au pas 8. Voir le [§47 du rapport unique](analyses/analyse-base-colorimetrique.md#47-validation-des-exports-neutres-rec2020-avec-calibration--15-octobre-2026)
et sa preuve JSON horodatée. Écart absolu moyen de luminance par scène R6 :
0,503 %. Les trois R7 restent plus lumineux de 2,555 à 4,632 %, avec un cadrage
différent à harmoniser ; des écarts de codes hauts persistent. Ce contrôle
confirme l'application de la calibration, pas la fidélité physique, la parité
LR ni la validation de tous les réglages sur le nouveau master.

**Résidu R7, étude du 15 octobre :** un coefficient candidat de rendu
**−0,02 EV avant DCP** (gain 0,986233, baseline effective +0,33 au lieu de +0,35)
est identifié par recalage et quinze essais natifs ; MAE Y normalisée moyenne
réduite de 25,78 % sur le masque non écrêté. Voir le
[§48 du rapport unique](analyses/analyse-base-colorimetrique.md#48-résidu-r7--recalage-et-coefficient-candidat--15-octobre-2026).
**Au terme de l'étude du 15 octobre, non intégré et non validé visuellement** : trois R7 à ISO
20000/32000 seulement, résidus bleus/ombres et HL encore présents. La baseline
documentée DNG n'est pas réécrite et le coefficient ne s'applique pas aux R6.

**Mise à jour du 16 octobre :** le candidat est accepté par l'utilisateur et
intégré localement. Voir le [§49](analyses/analyse-base-colorimetrique.md#49-intégration-de-la-compensation-r7-au-chemin-dcp--16-octobre-2026)
et l'[ADR-0010](../decisions/ADR-0010-compensation-rendu-par-profil-dcp.md).
Rejeu : 16 R6 identiques au neutre précédent et 3 R7 identiques au candidat
+0,33 EV, au pas 8. La baseline source reste +0,35 et la compensation vaut
−0,02 EV ; calibration active et profils/ISO audités requis. Les limites
bas/moyen ISO, bleus/ombres et HL restent ouvertes. Build Windows, 22 CTest
et suite Python (235 tests, dont un ignoré) réussis ; pas de livraison GitHub.

**Restauration d'une ancienne recette, 16 octobre :** le
[§50](analyses/analyse-base-colorimetrique.md#50-retour-rouge-sur-0081-export-neutre-2--16-octobre-2026)
identifie l'export 0081 « −2 » comme exactement égal au rejeu non calibré au
pas 8. Le manifeste partagé a changé d'empreinte ; la recette conserve
l'ancienne empreinte malgré une calibration demandée. Le coefficient R7
n'est pas appliqué au R6. Il faut confirmer le manifeste courant dans l'IHM ;
une confirmation dédiée et un avertissement plus visible restent à prévoir.

**Correction implémentée ensuite le 16 octobre :** voir le
[§51](analyses/analyse-base-colorimetrique.md#51-ouverture-des-règles-r6r7-aux-nouvelles-photos-et-automatisme--16-octobre-2026)
et l'[ADR-0011](../decisions/ADR-0011-regles-raw-par-mode-et-configuration-vivante.md).
Manifeste schéma 3 vivant, calibration active par défaut, règles modèle/DCP/mode
sans liste de RAW ou d'ISO. Les 19 témoins restent identiques au pas 8 ; les
nouveaux ISO sont autorisés à l'essai, pas déclarés validés. Restauration d'un
manifeste modifié testée avec conservation des retouches ; 22 CTest et 235 tests
Python (un ignoré) réussis. La mise à jour des profils DCP/LCP reste contrôlée.

**Transition formats/caractérisations — 16 octobre :**
voir le [§52](analyses/analyse-base-colorimetrique.md#52-transition-des-formats-et-du-catalogue-de-caractérisations--16-octobre-2026)
et l'[ADR-0012](../decisions/ADR-0012-formats-extensibles-et-caracterisations.md).
Catalogue schéma 4, identités format/décodeur dans les données, callbacks de
vignettes dédiés et filtres d'ouverture dynamiques. Les 19 témoins gardent
0 code d'écart au pas 8 ([preuve v003](raw/integration-profile-rendering-v003-20261016T135724740625Z.json)).
Pas de nouveau boîtier certifié : le contrat caméra commun et la séparation
physique des règles empiriques restent à réaliser.

**Deuxième lot — contrat caméra :** `CameraSignal` centralise le rendu DCP de
l'ouverture et du changement rapide de profil ; contrôles de coordonnées,
WB, identité et valeurs finies. [§53](analyses/analyse-base-colorimetrique.md#53-contrat-rgb-caméra-et-rendu-dcp-commun--16-octobre-2026),
[preuve v004](raw/integration-profile-rendering-v004-20261016T140847990289Z.json) :
19 témoins inchangés au pas 8 ; 22 CTest et 235 tests Python (un ignoré) réussis.
La validation visuelle utilisateur couvre le premier lot ; la caractérisation
physique indépendante du DCP reste à réaliser.

La frontière commune d'import est contrôlée au
[§54](analyses/analyse-base-colorimetrique.md#54-frontière-dimport-commune-raw-et-images-développées--16-octobre-2026) :
23 CTest et 235 tests Python (un ignoré) réussis, tests JPG/PNG/TIFF avec ICC,
alpha, orientation, métadonnées, réimport d'un DNG linéaire exporté. Les 19 RAW
restent identiques au pas 8 ([preuve v006](raw/integration-profile-rendering-v006-20261016T142535955642Z.json)).
Ce contrôle ne qualifie pas tous les DNG ni tous les TIFF spécialisés.

Le cache partagé DCP/LCP est contrôlé au
[§55](analyses/analyse-base-colorimetrique.md#55-cache-partagé-borné-des-profils-dcplcp-préparés--17-octobre-2026) :
24 CTest et 235 tests Python (un ignoré) réussis. Les 19 RAW restent identiques
au pas 8 ([preuve v007](raw/integration-profile-rendering-v007-20261016T220959682955Z.json)).
Budget initial 64 Mio/16 entrées ; invalidation par contenu et concurrence
testées. Pas de CI GitHub couvrant les modifications locales non publiées.

## Recette manuelle — Préférences d’IHM

1. Ouvrir IPR, relever le chemin dans Affichage → Fichier de préférences…,
   déplacer/redimensionner la fenêtre et ouvrir plusieurs sections.
2. Changer canal de courbe, bande HSL, zone grading et format/qualité d’export,
   sans changer de réglage photo. Masquer un panneau via Affichage.
3. Fermer puis relancer : tous ces choix doivent revenir. Vérifier qu’un
   changement d’image restaure ses réglages `.ipr`, pas ceux de l’image précédente.
4. Maximiser, fermer, relancer, puis restaurer : la taille normale précédente
   doit être conservée. Ne pas relancer minimisé.
5. Avec plusieurs écrans, tester des coordonnées négatives et le redémarrage
   après déconnexion de l’écran qui hébergeait la fenêtre. Vérifier à 100/150/200 %
   de mise à l’échelle ; les limites minimales de l’IHM restent applicables.
6. Application fermée et après sauvegarde de l’INI, modifier `theme/canvas` et
   `layout/settingsWidth` : vérifier l’effet au lancement et l’absence de
   défilement horizontal. Restaurer ensuite les valeurs souhaitées.
7. Les clés `[future]` ne doivent déclencher aucune fonctionnalité ni changer
   le rendu des images.


État B5 complémentaire au 20 novembre 2026 : la campagne longue est terminée,
sans modèle CNN qualifié. Le [plan transfert/distillation](raw/b5-transfer-preparation-plan-v001-20261120T092313Z.json)
et la [faisabilité synthétique GPU SAM](raw/b5-sam-transfer-feasibility-v001-20261120T091646Z.json) sont prêts ;
ils ne valent pas validation de l'affinage, de l'export ou de l'IHM. Nouvelles
partitions et références à qualifier ; aucune photo test ouverte. Le détail
reste dans l'unique [rapport de détection](analyses/analyse-detection.md).

Complément B5 du 20 novembre : T1 photographique des têtes SAM réussi sur deux
cibles train, sans qualification de généralisation ([preuve](raw/b5-sam-photo-fit-summary-v001-20261120T094127Z.json)).
La confirmation du voyage du 60D impose la quarantaine événementielle de neuf
candidats train et huit candidats validation, car deux autres cas sont réservés
au test. La [liste manuelle révisée](raw/b5-transfer-event-safe-worklist-v002-20261120T095244Z.json)
remplace le premier lot ; ses nouveaux masques et groupes conditionnent T2.
Aucun pixel test ouvert, aucun modèle de production livré.

Complément B5 du 20 novembre, après revue utilisateur : les **25 masques de
12 photos** du lot de transfert sont tous enregistrés comme relus avec
confirmation humaine ; sources et masques vérifiés par empreinte.
[Export figé](raw/b5-transfer-human-reviewed-v001-20261120T161614Z.json),
[audit](raw/b5-transfer-review-audit-v001-20261120T161614Z.json).
Ce lot reste réservé à la validation, sans apprentissage ni ouverture du test.
Références assistées puis corrigées humainement, pas de revue indépendante en
aveugle ni de déclaration d'exhaustivité des catégories. Évaluation du modèle
sur ce lot encore à faire ; B5 reste partiellement validé (issue #30).

Évaluation du 20 novembre réalisée sur ces 25 objets : CNN v002 graines
1729/2718 à 40 960 pas non qualifiés en transfert (IoU médianes 0,0751/0,0918),
SAM officiel 0,6110 sur la même grille 512. Ni apprentissage ni test réservé.
Chargement vérifié par quatre rejeux train exacts. Les nouveaux résultats et
limites remplacent l'action « évaluation à faire » ci-dessus : voir le
[rapport](analyses/analyse-detection.md) et les
[mesures](raw/b5-transfer-evaluation-result-v002-20261120T162312Z.json).
La validation partielle reste ouverte (issue #30).

B5, bilan du 21 novembre : adaptation des seules têtes SAM réussie techniquement
sur 47 masques train/8 photos, deux graines à 32 768 pas. Sur les 25 objets relus
de validation, à 8 192 pas : IoU médiane 0,9204/0,9246, contre 0,6110 officiel,
mais huit/neuf objets régressent et arbres/ouvrages restent faibles. La suite
longue ne progresse pas davantage. Évaluation v2 corrigée pour respecter l'ordre
officiel d'interpolation des logits, référence officielle rejouée exactement.
[Synthèse](raw/b5-sam-night-summary-v001-20261121T101209Z.json),
[mesures courantes](raw/b5-sam-night-evaluation-result-v002-20261121T100716Z.json).
Candidats à relire par l'utilisateur, pas de qualification production, de
distillation CNN ou d'ouverture du test réservé. Issue #30 toujours ouverte.
