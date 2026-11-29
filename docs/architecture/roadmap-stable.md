# Feuille de route stable — IPR v1.Y.X

**État au 28 novembre 2026.** Le plan s'appuie sur `origin/dev` à `38decc4`
(`v0.8.148-beta`), la matrice de validation et les issues ouvertes.
Le détourage guidé accepté pour la bêta, avec le modèle SAM 2.1 Tiny adapté,
est intégré au moteur unifié depuis `v0.8.147-beta` (`705a578`).
La CI ciblée de `v0.8.148-beta` a réussi, avec les tests natifs sur les
quatre plateformes.
La qualification sur gestes réels, l'amélioration des contours et les
sélections automatiques ciel et sujet (D5) relèvent de la stable. La
qualification bêta se poursuit sur B6 (Retouche assistée) et B9 (fusion HDR).
B9 fait passer la mineure à `0.9`. Le ZIP Windows de la préversion finale
sur `dev` intégrera les modèles de débruitage et de détection.
[Validation B5](https://github.com/KimntexX/IPR/issues/41) ·
[CI de v0.8.148-beta](https://github.com/KimntexX/IPR/actions/runs/46141407671)

[Feuille de route bêta](roadmap-beta.md) ·
[Matrice de validation](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/matrice-validation.md) ·
[Dépôt et versions publiées](https://github.com/KimntexX/IPR/releases)

## 1. État des lieux hors lots bêta

| Sujet | Disponible aujourd'hui | Travail restant pour la stable |
| --- | --- | --- |
| Téléchargement public et mises à jour | Releases GitHub, archives et empreintes produites par la chaîne de publication | Site FR/EN sur le Raspberry Pi à `ipr.drive-photo.fr`, liens et empreintes vérifiés, contrôle de mise à jour désactivable et formulaire de contribution volontaire. [#35](https://github.com/KimntexX/IPR/issues/35) · [#36](https://github.com/KimntexX/IPR/issues/36) |
| Installation Windows | Installateur Inno Setup par utilisateur dans la CI, avec procédure de vérification du cycle de vie. ZIP autonome disponible. | Signature Authenticode d'un éditeur vérifié, contrôle après téléchargement sur Windows vierge, essais de mise à niveau et vérification des modèles livrés. Étudier en parallèle un paquet Microsoft Store si l'installation sans avertissement SmartScreen dès le premier téléchargement est requise. [#33](https://github.com/KimntexX/IPR/issues/33) |
| Compatibilité Linux et macOS | Standalone Linux ciblant Ubuntu 24.04 selon la documentation du paquet. Travail de déploiement macOS ouvert. | Périmètre exact par distribution et architecture, essai sur machine propre, validation du paquet macOS et signature/notarisation pour sa publication. [Paquets](../../packaging/README.md) · [#20](https://github.com/KimntexX/IPR/issues/20) |
| Bruit des boîtiers | Catalogue livré pour le R6 Mark III, estimateur à partir d'une photo compatible et indication « estimée » pour le parcours neuronal. Le script `build_noise_laws.py` convertit un banc de mesures déjà calculé. | Assistant local de prise de vues et qualification, loi réutilisable par boîtier et mode RAW, seuils de refus, deuxième boîtier CR2 qualifié, consommateur déclaré pour chaque débruiteur. [#32](https://github.com/KimntexX/IPR/issues/32) · [#34](https://github.com/KimntexX/IPR/issues/34) · [#35](https://github.com/KimntexX/IPR/issues/35) |
| Profils couleur et optiques | Calibration RAW et moteur DCP/LCP. Profils couleur Adobe lus localement dans la bêta. | Profils IPR mesurés sur mire pour les boîtiers retenus, parcours utilisateur de création, validation sur scènes réservées et décision de distribution des corrections optiques. [#26](https://github.com/KimntexX/IPR/issues/26) · [#38](https://github.com/KimntexX/IPR/issues/38) · [#39](https://github.com/KimntexX/IPR/issues/39) |
| Documentation, interface et support | Manuels, documentation technique et matrice de validation. | Interface FR/EN, sélecteur de langue, messages d'erreur et mémos d'aide traduits, manuels synchronisés avec le build livré et procédure de diagnostic partageable à la demande. [#17](https://github.com/KimntexX/IPR/issues/17) · [#37](https://github.com/KimntexX/IPR/issues/37) |
| Interopérabilité et robustesse du rendu | Export DNG ouvert dans Lightroom. Preuves de non-régression et matrices existantes. | Mesurer ouverture et rendu dans Photoshop et DxO si annoncés, éprouver migration des recettes et actifs, traitement annulé et disque plein. Publier la portée constatée. [#9](https://github.com/KimntexX/IPR/issues/9) · [#21](https://github.com/KimntexX/IPR/issues/21) · [#40](https://github.com/KimntexX/IPR/issues/40) |

## 2. Périmètre proposé pour la première stable

- **Windows x64 en priorité**, avec installateur et ZIP portable. Maintenir
  Linux dans la première stable si son paquet passe la recette sur la cible
  annoncée. Décider séparément pour macOS Apple Silicon et Intel, selon les
  preuves disponibles et la capacité à tenir le support.
- **Valider tous les panneaux livrés sur les boîtiers effectivement détenus
  et retenus**, avec accord de l'utilisateur avant le premier tag stable.
  Démarrer la campagne par R6 Mark III (CR3) et 60D (CR2). Vérifier le statut
  du R7, déjà présent dans des campagnes. L'issue des profils cite le 2000D
  et le 6D Mark II à réception de leurs corpus. Garder le R5 comme extension
  de corpus annoncée, à reclasser dans le périmètre si confirmé.
- Figer par boîtier les modes réels à couvrir (RAW complet, C-RAW ou autres
  variantes disponibles), les plages ISO, les objectifs témoins et les
  panneaux utilisables. La validation d'un RAW par le décodeur, l'existence
  d'un profil couleur et la qualification du bruit donnent trois preuves
  distinctes.
- Livrer les profils couleur IPR et l'assistant de qualification locale du
  bruit. Conserver le classique comme parcours de référence lorsque
  l'accélération ou le modèle neuronal compatible manque. Mesurer le rendu
  sur la machine de référence, puis vérifier le parcours de base sur une
  configuration moins équipée.

Au jalon de cadrage, inscrire dans la matrice le périmètre confirmé et les
preuves requises par cellule. Chaque restriction visible (format, mode RAW,
plateforme, accélération, export tiers) doit être cohérente dans l'IHM, le
manuel et la page de téléchargement.

## 3. Assistant de qualification du bruit

### Parcours de l'utilisateur

1. Lancer **Qualifier le bruit d'un boîtier** dans l'application. L'assistant
   présente le protocole et demande un dossier de RAW. Il détecte marque,
   modèle, mode RAW et ISO, puis affiche les séries trouvées et manquantes.
2. À chaque ISO à qualifier, fournir **8 noirs bouchon fermé** et des paires
   d'aplats uniformes à **7 à 8 niveaux d'exposition** utilisables. Décrire
   la lumière continue stable, le cadrage fixe et les réglages de boîtier
   à désactiver. Reporter les seuils et exceptions dans le protocole,
   avec liste des prises à refaire en cas de dérive.
3. Lancer le calcul local en tâche annulable. Afficher les mesures retenues,
   la couverture ISO, les clichés refusés et les raisons. Prévoir une
   validation sur des noirs et aplats réservés et, pour le rendu neuronal,
   des scènes réelles avec détails fins et ombres.
4. Enregistrer un **profil de bruit local** après réussite des contrôles.
   Afficher sa provenance et ses limites. Permettre son import, son export
   et sa désactivation. Le moteur reconstitue la carte de bruit $\sigma$ de chaque
   photo en fonction de son signal.

### Moteur et preuves

- Exploiter la mosaïque après soustraction du noir, avant dématriçage. Pour
  chaque position CFA Bayer et ISO, ajuster la loi de variance
  $\sigma^2(s)=a\max(s,0)+b$. Utiliser l'écart des paires éclairées pour
  estimer la variance temporelle en contrôlant le décalage d'exposition.
  Les noirs fournissent une mesure indépendante de la variance de lecture.
  Vérifier aussi la structure des résidus et les écarts entre modes RAW.
- Contrôler homogénéité, dérive, saturation, répétitions, nombre de niveaux
  admissibles, validité de l'ajustement et incertitude. Vérifier les unités
  à la frontière entre DN capteur et signal normalisé. Interpoler seulement
  dans une plage qualifiée et compatible. Documenter la limite du modèle
  pour le bruit fixe ou corrélé.
- Identifier la source de loi utilisée par photo avec les statuts **catalogue
  IPR**, **profil local**, **estimation sur la photo** ou **indisponible**.
  Définir et tester la priorité entre loi officielle et locale, avec
  résolution par boîtier, mode et ISO. En cas d'échec d'une qualification,
  préserver le profil précédent. Si le RAW est incompatible, afficher la
  raison et conserver le traitement de base disponible pour ce format.
- Tester d'abord la reproductibilité du R6 Mark III, puis le transfert au
  60D. Comparer l'estimateur sur photo, la loi locale et la loi de référence
  sur des captures réservées. Mesurer le rendu, les résidus et la latence
  dans IPR. Raccorder chaque consommateur du classique et du neuronal après
  avoir vérifié qu'il interprète correctement la loi.
- Prévoir un rapport JSON versionné pour les mesures de qualification.
  L'utilisateur peut prévisualiser puis exporter un JSON de contribution
  distinct et le déposer sur `ipr.drive-photo.fr`. Le paquet contient
  marque, modèle, firmware, mode RAW, ISO, paramètres mesurés et résultats
  des contrôles. Les RAW, chemins personnels, numéros de série et coordonnées
  GPS restent sur le poste. Le générateur local fonctionne hors ligne.
  Le catalogue IPR évolue après revue par un mainteneur.

[Protocole bruit](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/protocols/protocole-bruit.md) ·
[Qualification](https://github.com/KimntexX/IPR/issues/34) ·
[Contribution au catalogue](https://github.com/KimntexX/IPR/issues/35)

## 4. Distribution, installation et mise à jour

### Site sur Raspberry Pi et contributions

Le Raspberry Pi héberge le site FR/EN à l'adresse publique
`https://ipr.drive-photo.fr`. Le site présente les prérequis par OS, les
boîtiers qualifiés et les canaux stable et bêta. Les téléchargements
volumineux restent servis par GitHub Releases. Le site affiche la taille, la
version et le SHA-256 de l'artefact exact. Le manifeste de mise à jour vient
de la release qualifiée. Le bouton **Vérifier les mises à jour** et le
contrôle périodique activable consultent ce manifeste en HTTPS. L'utilisateur
choisit quand télécharger et installer. Si le Pi est indisponible,
l'application continue de fonctionner.

Avant la mise en ligne, vérifier la gestion DNS de `drive-photo.fr`,
l'accessibilité depuis Internet et le renouvellement automatique de TLS.
Choisir l'accès public direct ou un relais HTTPS selon l'adressage fourni
par l'opérateur. Isoler le service web du stockage photo existant avec un
compte dédié et un répertoire de données séparé. Le compte public doit
pouvoir accéder uniquement à ses propres fichiers. Vérifier l'accès depuis
un réseau extérieur, le redémarrage et la restauration du service.
[Validation TLS avec Let's Encrypt](https://letsencrypt.org/docs/challenge-types/)

Le formulaire accepte uniquement le format JSON de contribution IPR,
versionné et de taille bornée. Le service valide le schéma et les valeurs
avant de placer le dépôt dans une file privée, puis renvoie un accusé de
réception. Prévoir une limite de fréquence, la détection des doublons et
une durée de conservation annoncée. Le mainteneur examine les résultats,
les conditions de mesure et la cohérence des paramètres avant toute
intégration au catalogue. Tester l'acceptation d'un dépôt valide, les refus
et la reprise après indisponibilité, avec le formulaire désactivable
indépendamment de la page de téléchargement.

### Confiance et installation Windows

Garder Inno Setup et le ZIP portable. Exiger une signature **Authenticode
horodatée**, émise par une autorité reconnue par Windows pour l'identité
d'éditeur retenue. Signer les exécutables IPR livrés dans le ZIP et dans
l'installateur, ainsi que l'installateur et le désinstalleur. Protéger la clé
de signature, conserver la même identité entre les releases et générer les
empreintes après signature. La CI de livraison vérifie la chaîne de
confiance, le nom d'éditeur et l'horodatage. Un candidat qui échoue à ces
contrôles ne peut être publié.

Comparer Azure Artifact Signing et un certificat de signature de code
selon le titulaire retenu. Microsoft propose Public Trust aux organisations
éligibles de l'Union européenne et réserve actuellement l'inscription
individuelle aux États-Unis et au Canada. Démarrer la vérification
d'identité au cadrage pour tenir compte du délai d'émission.
[Éligibilité Azure Artifact Signing](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart)

Windows peut afficher un avertissement SmartScreen sur un fichier signé
tant que le binaire ou l'éditeur a peu de réputation. Un certificat EV ne
supprime pas cette étape. Si l'absence d'avertissement dès le premier
téléchargement est un critère de lancement, instruire dès S1 un canal
Microsoft Store, en complément de l'installateur du site, avec contrôle
de la certification et des contraintes de packaging.
[SmartScreen et distribution Microsoft Store](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation)

Sur un Windows vierge, télécharger l'artefact via le site et contrôler
l'éditeur affiché, le comportement SmartScreen avec les protections
actives, puis l'installation, le lancement, la mise à niveau et la
désinstallation. Utiliser un compte standard, un chemin avec accents et
une version précédente. Préserver préférences, profils, sources, recettes
et actifs `.ipr-data`. Les associations de fichiers restent facultatives.
Éprouver l'ouverture et l'export hors ligne avec les bibliothèques,
configurations et modèles effectivement fournis.

### Publication

Conserver les deux barrières de la promotion actuelle
(CI complète sur le SHA `dev` et CI production verte sur le SHA `main`
exact). Tracer le code, les assets, les notices et les résultats de la
recette du candidat. Auditer la licence IPR déjà déclarée
(`AGPL-3.0-or-later`), les notices des dépendances et la provenance des
poids et profils effectivement distribués. Ouvrir une procédure de support
avec version, OS et journal que l'utilisateur peut relire avant partage.

[Build Windows](build-windows-standalone.md) ·
[CI et paquets](ci-et-build-multiplateforme.md) ·
[Installeur](https://github.com/KimntexX/IPR/issues/33) ·
[Site et mises à jour](https://github.com/KimntexX/IPR/issues/36)

## 5. Jalons et dépendances

### Entraînement du U-Net de netteté

La netteté classique a fait ses preuves et reste la solution retenue pour
la bêta. L'entraînement d'un U-Net dédié à la netteté rejoint le jalon S4
de la stable. Le premier objectif est de corriger un flou léger, avec un gain
visible à 100 % sur les contours et les textures fines.

1. Préparer des paires flou/net et réserver des scènes et séances entières
   pour l'évaluation. Utiliser un flou contrôlé pour les premières mesures,
   puis vérifier le résultat sur de vraies prises.
2. Sur le chemin RAW Bayer, comparer à budget égal un U-Net initialisé avec
   les poids du débruitage et la même architecture initialisée de zéro.
   Garder les poids du débruitage livrés comme référence distincte. Si
   l'objectif retenu couvre aussi JPEG et TIFF, évaluer un U-Net RGB dédié
   après dématriçage pour le RAW et sur le RGB décodé pour les autres formats.
3. Comparer chaque candidat à la netteté classique sur les scènes réservées.
   Contrôler les halos, les contours doubles, le grain, les couleurs et les
   textures inventées. Mesurer l'interaction avec le débruitage, la latence et
   la mémoire sur la machine de référence. Prolonger l'entraînement selon
   les résultats du pilote.
4. Soumettre une planche comparative à l'utilisateur. Raccorder et qualifier
   le modèle comme option seulement si le gain visuel est confirmé et que
   les ressources le permettent. La netteté classique reste disponible.

[Suivi de la netteté classique](https://github.com/KimntexX/IPR/issues/13)

### Calendrier

Les durées sont des **estimations de travail par lot**, à compter de son
démarrage. Plusieurs lots se chevauchent. Les délais de prise de vue, de
signature et d'accès aux machines de recette restent à fixer.

| Jalon | Durée indicative | Dépendances et résultat vérifiable |
| --- | --- | --- |
| **S0 · Cadrer la v1** | 1 semaine | Confirmer les boîtiers, variantes RAW, plateformes, corpus et machine de référence. Vérifier les conditions réseau du Pi et l'identité de signature Windows. Figer la matrice des essais et les critères par panneau. |
| **S1 · Qualifier la distribution** | 2 à 4 semaines | En parallèle de S2/S3. Mettre le site FR/EN en recette HTTPS sur le Pi, relier son manifeste à une release de recette et valider l'installateur signé en téléchargement réel. Instruire le canal Store si requis et démarrer la localisation en parallèle. |
| **S2 · Qualifier le bruit** | 3 à 6 semaines | Après cadrage des captures et du contrat CFA. Livrer le calcul local sur dossier RAW, la preuve indépendante R6 Mark III/60D et le branchement des profils dans IPR. Qualifier le format de contribution et tester sur le Pi le dépôt et la revue de bout en bout. |
| **S3 · Qualifier la couleur** | 4 à 8 semaines | Après acquisition des mires et scènes réservées. Calculer, publier et qualifier les profils IPR du périmètre confirmé, créer l'assistant de calibration couleur et décider du parcours optique. [Autonomie des profils](references/etude-autonomie-profils-camera.md) |
| **S4 · Stabiliser les usages** | 2 à 4 semaines pour la recette | Dès qu'un candidat bêta intégrable est disponible, puis rejouer après S2/S3. Qualifier migration, historique et exports, essais sur machine propre et recette photographique par panneau. Évaluer le détourage sur gestes réels relus et figés. Examiner la cible de 85 % séparément par type de geste et contrôler les débordements et détails fins. Lancer en parallèle le pilote U-Net de netteté une fois les paires prêtes. La durée de l'entraînement long sera estimée à partir du pilote. |
| **S5 · Livrer la première stable** | 1 à 2 semaines | Après S1 à S4 et clôture des défauts bloquants dans la matrice. Vérifier signature, téléchargement, installation, profils, modèles, export, pages FR/EN et dépôt volontaire sur les artefacts exacts. Obtenir l'accord utilisateur, promouvoir puis publier. |

Le chemin critique passe par les captures et mires, les profils bruit et
couleur, puis la validation photographique sur les boîtiers retenus avant
le candidat final. Avec les corpus disponibles et les lots en parallèle,
l'enveloppe indicative est de **8 à 15 semaines**. L'installateur et le site
peuvent avancer pendant l'acquisition des corpus. Le rattachement d'un
numéro `v1.Y.X` intervient à la livraison
validée. Après la première stable, `Y` suit les livraisons fonctionnelles
et `X` les correctifs.

## 6. Évolutions proposées après la première stable

- Poursuivre les décodeurs Canon propres par priorité CR3/R6 Mark III puis
  CR2/60D, puis R5 et 6D Mark II. Qualifier les modes complets et compressés
  pris en charge et la parité à `unpack()`. Garder LibRaw disponible pour
  les autres marques. Réexaminer cette priorité au jalon S0 si un défaut
  de décodage empêche la validation d'un boîtier retenu.
  [Roadmap décodeurs RAW](roadmap-decodeurs-raw.md)
- Étendre progressivement la segmentation à la détection automatique
  du ciel et du sujet (D5), puis aux autres familles et au guidage textuel
  suivant le chantier B5. Planifier les
  raffinements lourds et l'extension de corpus par familles après les
  mesures sur le lot indépendant.
- Étendre la couverture au-delà de la première matrice d'OS et de boîtiers.
  Qualifier les accélérateurs additionnels, les corrections optiques IPR,
  la gestion avancée des profils écran et les variantes d'exports HDR
  selon leurs propres preuves.
  [Affichage ICC](gestion-couleurs-affichage.md) ·
  [Fusion HDR](fusion-hdr.md)

Pour le HDR, la stable reprend les essais à forte dynamique, le rejet des
fantômes et l'interopérabilité DNG externe. Le design du panneau Masques
rejoint aussi la stable. [Suivi HDR](https://github.com/KimntexX/IPR/issues/40) ·
[Panneau Masques](https://github.com/KimntexX/IPR/issues/24)

La planification de ces évolutions reste subordonnée au périmètre confirmé
au jalon S0 et à la validation des fonctions livrées.
