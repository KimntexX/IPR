# Analyse des corrections optiques

Rapport évolutif des corrections d'objectif (distorsion, vignettage, aberration chromatique latérale).
Protocole : [protocole-optique.md](../protocols/protocole-optique.md). Suivi :
[#26](https://github.com/KimntexX/IPR/issues/26) (profils LCP) et
[#45](https://github.com/KimntexX/IPR/issues/45) (profil écrit par le boîtier).

## 3 décembre 2026 — Agrandissement des profils Adobe (`AutoScale`)

**Constat.** Une correction de distorsion en coussinet ramène les bords vers le centre. Lightroom agrandit alors l'image jusqu'à remplir
les coins, sauf si le profil le refuse. IPR n'agrandissait jamais et répétait les derniers pixels, d'où des traînées au bord.

**Réglage du profil.** Les fichiers LCP d'Adobe portent `stCamera:AutoScale`. Sur les 3 633 profils installés sur le poste de mesure,
3 577 ne l'ont pas, 52 valent « False » et 4 « True ». Le RF 24-105 F2.8 L IS USM Z a deux fichiers aux 294 entrées et coefficients
identiques. Le premier dit « False », le second, « v2 », dit « True ».

**Règle retenue.** IPR agrandit l'image jusqu'à ce que chaque pixel du cadre ait une source, sauf si `AutoScale` vaut « False ».
Une correction en barillet ne demande aucun agrandissement. Entre deux versions d'un même profil, la recherche automatique prend
la plus récente. Une photo déjà enregistrée avec une version plus ancienne passe elle aussi à la plus récente, sur décision de
l'utilisateur du 3 décembre : à l'ouverture avec un message dans le panneau RAW, au préchargement, à l'export par lot et quand une étape
de l'historique est restaurée. Un profil dont le fichier a changé est signalé, jamais remplacé.

### Sigma 70-200 F2.8 DG OS HSM S018 à 200 mm, R6 Mark III

Profil sans `AutoScale`. La photo `6V1A0001` montre la Lune sur fond noir : elle donne **un seul point**, à 32 % du chemin vers le coin.

| Déplacement de la Lune quand le profil est activé | |
| --- | ---: |
| Lightroom | +2,037 % |
| IPR avant | −0,241 % |
| IPR après | +1,960 % |

Les coefficients seuls donnent −0,242 %, et +2,046 % avec l'agrandissement qui remplit les coins (×1,0229). Sans profil,
les deux logiciels coïncident à 0,5 px près. Avec, l'écart passe de 30 px à moins de 1 px.

### RF 24-105 F2.8 L IS USM Z, R6 Mark III

Écart radial d'IPR par rapport à l'export Lightroom « Paramètres de l'appareil », médiane par bande, du centre vers les coins.

| Photo | Version | 15–35 % | 35–55 % | 55–75 % | 75–100 % |
| --- | --- | ---: | ---: | ---: | ---: |
| `6V1A9539`, 105 mm | avant | −2,58 % | −2,19 % | −2,02 % | −2,45 % |
| | après | +1,11 % | +1,55 % | +1,73 % | +1,27 % |
| `6V1A0032`, 24 mm | avant et après | −0,24 % | −0,15 % | −0,05 % | −0,06 % |

À 105 mm, les traînées au bord disparaissent. L'écart restant vient du profil écrit par le boîtier, que Lightroom utilise par défaut
et qu'IPR ne lit pas encore (#45). Avec le premier profil Adobe choisi à la main, Lightroom n'agrandit pas, et IPR non plus.

### Limites et suites

- La distorsion du Sigma à 200 mm n'est vérifiée qu'en un point. Une photo détaillée jusque dans les coins reste à comparer.
- « True » n'a pas été mesuré dans Lightroom : IPR le traite comme l'absence du réglage.
- Le cadrage des photos déjà retouchées change quand leur profil demande l'agrandissement, masques et retouches locales compris.
  La version du moteur de rendu change, et le panneau RAW le signale.
- Le panorama multiplie la focale en pixels par cet agrandissement.

[Mesures](../raw/lens-autoscale-v001-20261203T174018Z.json)
