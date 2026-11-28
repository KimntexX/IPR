# Constituer le corpus de sélection et de reconnaissance B5

État du 16 novembre 2026. Guide pratique pour l'utilisateur, sans prérequis
d'annotation ou d'apprentissage automatique.

## 1. Ce que nous préparons

Le travail se fait en deux étapes :

1. **Délimiter une zone demandée** : vous désignez une personne, une prise,
   un bâtiment ou une région ; le modèle doit produire son contour, même si
   nous ne lui avons pas encore appris le nom de sa catégorie.
2. **Associer des catégories aux zones** : personnes, animaux, ciel, bâtiments,
   etc. Le logiciel pourra alors proposer des sélections sans clic sur chaque
   objet. Nous réutiliserons les masques correctement annotés de la première étape.

```mermaid
flowchart LR
    P[Photo originale] --> M[Masque manuel]
    P --> S[Proposition SAM facultative]
    S --> C[Correction manuelle]
    M --> R[Relecture et intention]
    C --> R
    R --> E[Export des annotations relues]
    E --> A[Étude de segmentation]
    E --> O[Étude des catégories et préfiltres]
```

Deux parcours sont prévus dans IPR : **préfiltres** (ciel, arrière-plan,
humains, animaux) et **sélection désignée par l'utilisateur**. La désignation
par texte est reportée après la version stable. Le présent outil prépare les
données : il n'entraîne pas de réseau et ne raccorde pas ces parcours dans IPR.

SAM 2.1 tiny reste notre assistant d'exploration et un témoin de comparaison.
Ses propositions ne sont pas les bonnes réponses par définition. Le choix de
l'architecture du futur modèle, de son initialisation et de sa stratégie
d'apprentissage reste une étude séparée.

### Les mots employés

| Terme | Signification dans ce travail |
| --- | --- |
| Photo | Une image source distincte. Dix exports du même cliché ne font pas dix photos indépendantes. |
| Objet / instance | Une zone particulière : la personne de gauche, pas toutes les personnes mélangées. |
| Catégorie | Le nom générique : Personne, Animal, Bâtiment, Ciel… |
| Masque | Une image de même taille que la photo orientée : pixels appartenant à l'objet, extérieurs ou incertains. |
| Annotation | Le masque, l'intention, la catégorie éventuelle, les clics et leur provenance. |
| Groupe | Des prises qui pourraient se ressembler fortement : séance, rafale, mêmes objets et même décor. |
| Proposition | Un résultat du modèle, encore à vérifier par une personne. |
| Référence | Une annotation acceptée après relecture humaine, avec ses limites déclarées. |

## 2. Combien de photos préparer ?

Ces nombres sont **des estimations de planification pour notre projet**, pas
un minimum scientifique garantissant les performances d'un réseau.

| Lot | Photos distinctes | Masques relus | Usage |
| --- | ---: | ---: | --- |
| Prise en main | 12 à 20 | 25 à 40 | Vérifier nos consignes et l'ergonomie avant une annotation importante. |
| Premier banc pilote | **120** | **au moins 240**, idéalement 300 à 360 | Comparer les méthodes, préparer une première adaptation et découvrir les catégories manquantes. |
| Étape suivante indicative | 300 à 500 | 1 000 ou davantage | Étendre les situations selon les erreurs mesurées ; décision après le pilote. |

Le premier banc ne suffit pas à garantir un modèle généraliste entraîné depuis
zéro. La quantité finale dépendra du modèle, de la diversité et des résultats
sur des scènes non utilisées pour l'apprentissage. Nous la réviserons avec des
courbes d'apprentissage plutôt qu'en promettant un résultat à un nombre fixe.

Pour les 120 photos, viser approximativement **80 apprentissage / 20 validation /
20 test final**, réparties en au moins 24 groupes indépendants. Ces effectifs
ne doivent pas casser les groupes pour obtenir un compte exact. Répartir aussi
les boîtiers entre les ensembles quand le corpus le permet.

Le catalogue préparé contient déjà **95 photos proposées**, dans 48 groupes :
69 du 60D, 24 du R6 Mark III et 2 du R7. Il propose 55 photos d'apprentissage,
20 de validation et 20 de test. Ce ne sont pas 95 photos déjà qualifiées ni
annotées : leur contenu et leur répartition restent à vérifier. Si toutes sont
utilisables, environ 25 photos supplémentaires permettraient d'atteindre 120 ;
il en faudra davantage si certaines sont redondantes ou ne couvrent pas les besoins.
Il n'est donc pas nécessaire de refaire immédiatement 120 prises.

### Couverture à rechercher pour le pilote

- **Personnes** : au moins 20 photos différentes ; personnes seules et groupes,
  entières et partiellement visibles, cheveux, vêtements proches du fond,
  postures variées. Éviter de se limiter à une seule personne ou une seule salle.
- **Animaux** : au moins 20 photos différentes ; plusieurs individus et, si
  possible, plusieurs types (par exemple chien, chat, oiseau). Ce premier lot
  ne permettra pas de promettre la reconnaissance de toute espèce.
- **Ciel** : au moins 20 photos, avec horizons simples puis branches, toits,
  montagnes, ciel clair et nuageux. Ne pas assimiler une fenêtre blanche au ciel
  sans pouvoir le déterminer.
- **Objets et bâtiments** : au moins 20 photos, formes simples puis objets qui
  touchent ou ressemblent au fond ; façades, tours, prises d'escalade, mobilier.
- **Régions naturelles** : au moins 20 photos couvrant eau, végétation, roche,
  cascade, sol et transitions difficiles. Ce sont des exemples de segmentation,
  pas l'obligation d'apprendre toutes ces catégories immédiatement.

Une même photo peut couvrir plusieurs lignes. Ce sont des objectifs de
diversité, pas cinq lots strictement séparés ni des quotas à remplir avec
vingt vues presque identiques. Pour les catégories prioritaires, rechercher
leur présence dans les trois ensembles et des photos où elles sont absentes.

## 3. Comment choisir ou prendre les photos

### Matériel et réglages

Vos boîtiers et objectifs habituels suffisent. Pas de mire, fond gris ou
trépied imposé : nous apprenons des limites et des catégories, pas une
calibration colorimétrique. Garder les originaux RAW si disponibles et fournir
un rendu JPEG ou PNG pour l'annotateur. Les JPEG existants peuvent convenir.

Utiliser un rendu lisible, une balance des blancs raisonnable et une exposition
qui permette de voir le sujet. Éviter d'appliquer une suppression d'objet ou un
effet créant de faux contours. Conserver la recette du rendu lorsqu'elle existe.
L'outil oriente la photo selon l'EXIF et utilise son profil ICC ; sans profil,
il suppose sRGB et cette hypothèse devra rester déclarée.

Pour commencer : environ deux tiers de scènes faciles ou intermédiaires,
un tiers de scènes difficiles. C'est une proposition de lot, pas une règle
statistique du modèle. Inclure ensuite les défauts de nos essais : personne
contre une autre personne, falaise contre cascade, bâtiment de couleur proche
du voisin, petits objets, trous et parties fines.

### Ce qui apporte de nouvelles informations

Changer de décor, de sujet, d'échelle, de point de vue et d'éclairage est plus
utile que prendre une longue rafale immobile. Deux à quatre vues suffisamment
différentes d'une scène peuvent être utiles, mais restent dans le même groupe.
Un recadrage, une rotation, un développement différent ou une version
débruitée du même cliché restent liés à l'original.

Ne pas rechercher uniquement des photos « parfaites » : les scènes difficiles
sont nécessaires. En revanche, si personne ne peut déterminer une limite,
la zone doit être marquée incertaine ; il ne faut pas inventer le contour.

### Déposer de nouvelles images

Conserver les originaux dans leurs dossiers habituels. Préparer une liste de
chemins des rendus à ajouter et noter pour chaque ensemble : boîtier, date,
lieu/décor et éventuelles rafales. Me transmettre cette liste ou le dossier :
je préparerai une nouvelle version du catalogue avec les groupes. **Ne pas
modifier à la main la répartition du catalogue actuel**, ni déplacer ses
sources pendant l'annotation. Une empreinte contrôle le contenu ; elle ne
remplace pas une sauvegarde.

## 4. Ouvrir le bon outil

Double-cliquer sur **`build-patch_detection/Start-B5-Corpus.cmd`** dans le
worktree `patch_detection`. Le navigateur doit afficher « Constitution du
corpus B5 ». Ce service local ne charge pas SAM et n'envoie pas de photo.

Les lanceurs ont des rôles différents :

| Outil | Rôle |
| --- | --- |
| `Start-B5-Selection.cmd` | Explorer les propositions de SAM et enregistrer des essais. |
| `Start-B5-Corpus-Assistant.cmd` | Même assistant, étendu aux 75 photos d'apprentissage/validation du corpus, sans test final. |
| `Start-B5-Annotation.cmd` | Ancien parcours d'annotation manuelle du comparatif D2 ; ses données sont conservées. |
| **`Start-B5-Corpus.cmd`** | Décrire, corriger, relire et exporter le nouveau corpus d'apprentissage. |

Le nouveau corpus est séparé, sous `tests/image/training-corpus/b5/`. Vos sept
références manuelles et les 17 essais déjà reçus restent dans leurs dossiers
d'origine. Les essais SAM sont proposés comme points de départ pour les
photos correspondantes, pas automatiquement importés comme références. Les
sept masques manuels déjà terminés sont repris comme **brouillons**, avec leurs
gestes reproduits à l'identique et leur provenance. Ils ne sont ni reclassés
ni certifiés automatiquement : choisissez-les dans « Objet existant »,
complétez catégorie et étendue, puis relisez-les avant de les exporter.

La colonne gauche défile : les commandes de validation et d'inventaire sont
plus bas que les outils de dessin. Le message en bas de l'image indique le
résultat ou la raison du refus d'une sauvegarde.

## 5. Annoter un premier objet, étape par étape

### A. Décrire la demande

1. Choisir une **Photo**.
2. Dans **Objet existant**, garder « Nouvel objet » pour un nouveau sujet.
3. Remplir **Objet voulu** avec un nom distinct : « personne de gauche »,
   « tour centrale », « cascade », « prise rouge en haut ».
4. Choisir la **Catégorie** si elle est connue. « Zone sans catégorie » est
   autorisé pour préparer la segmentation seule ; elle ne devient pas une
   catégorie de reconnaissance.
5. Décrire l'**Étendue exacte**. Exemple : « Toute la personne visible à gauche,
   cheveux et chaussures compris ; sans la personne voisine ». Pour une façade :
   « Bâtiment bas blanc, toit inclus, sans la tour derrière ».

Le nom et l'étendue comptent : « humain » ne dit pas si vous voulez la personne
entière ou seulement sa tête. Un objet visible est annoté dans ses parties
visibles ; **ne pas dessiner la partie cachée derrière un autre objet**.

### B. Choisir le point de départ

- **Manuel** : laisser le masque vide et tracer son contour.
- **Assisté** : dans **Point de départ**, sélectionner l'identifiant d'un essai
  SAM correspondant à la photo, puis **Importer dans un nouvel objet**. Cette
  opération ouvre un nouvel objet en brouillon ; remplir ensuite son intention.

Si aucune proposition n'existe pour cette photo : ouvrir
**`Start-B5-Corpus-Assistant.cmd`** dans un autre onglet, retrouver le fichier,
tracer si nécessaire un cadre (**C**, cliquer-glisser), puis cliquer dans le
sujet (**P**). Choisir la bonne vignette, corriger avec **P** / **N** et
enregistrer l'essai. Le raffinement de la proposition choisie est coché par
défaut ; il peut être désactivé si la sélection se bloque. Revenir au corpus,
cliquer **Actualiser les propositions SAM sauvegardées**, puis importer
l'identifiant affiché après la sauvegarde. Ce parcours ne concerne pas le test.

L'importation ne reprend pas le nom de l'ancien objet comme vérité : vous avez
parfois choisi plusieurs objets sur la même photo. La proposition d'origine
reste intacte. Son masque réduit est agrandi à la taille de la photo, mais
**cet agrandissement ne crée pas de détails**. Vérifier et corriger les bords
au zoom avant de l'accepter. Le modèle, l'essai et les empreintes restent tracés.

Sur le **test final**, l'importation de proposition est refusée : les références
doivent être préparées manuellement, sans suivre le candidat que nous noterons.
Il faut également veiller à ne pas utiliser une assistance non tracée ailleurs.

### C. Construire ou corriger le masque

1. Cliquer **Contour à remplir**, placer des points autour du sujet et fermer
   avec **Entrée**. Commencer par les grandes limites ; utiliser ensuite le pinceau.
2. Utiliser **Pinceau objet** pour ajouter des parties oubliées.
3. Utiliser **Effacer / fond** pour retirer les débordements et créer les trous
   réels : entre les bras, entre des pieds, fenêtre ouverte laissant voir le fond.
4. Utiliser **Bord incertain** pour les pixels impossibles à attribuer clairement.
   Ils seront exclus des erreurs d'apprentissage, pas forcés dans l'objet ou le fond.
5. Ajouter au moins un **clic dans l'objet**, loin du bord, pour le banc interactif.
   Un clic négatif est facultatif, mais doit être réellement dans le fond.

Il n'est pas nécessaire de placer des dizaines de clics pour préparer
l'apprentissage. Nous pourrons ensuite générer différents exemples de clics
et de cadres à partir des masques relus ; cette génération ne remplace pas
votre travail de délimitation et sera qualifiée séparément.

Le vert indique l'objet, l'orange l'incertitude. Le pinceau de fond retire le
vert ; il ne peint pas toute la photo comme un nouveau « fond sémantique ».
Pour les grands objets, tracer au zoom ajusté puis contrôler à **100 %**.
À 100 %, un pixel source correspond à un pixel de l'écran du canevas avant
mise à l'échelle du navigateur. Ne pas laisser un zoom navigateur inhabituel
faire croire à une inspection plus fine de la source.

### D. Vérifier, puis enregistrer

Pour chaque objet, contrôler :

- tout le sujet demandé est inclus, mais aucun voisin n'a été ajouté ;
- les parties cachées ne sont pas inventées et les trous sont présents ;
- les bords suivent la photo aux endroits visibles ;
- les cheveux ou surfaces transparentes réellement ambigus sont signalés,
  sans une large bande d'incertitude qui masquerait tous les défauts ;
- nom, catégorie et étendue correspondent au masque ;
- le clic positif est dans le vert, les négatifs dans le fond.

Ensuite :

1. Cocher **Contour complet vérifié**.
2. Choisir **Corrigé · à relire** et sauvegarder si vous interrompez la séance.
3. Pour accepter l'objet, le relire, renseigner **Auteur de la relecture**,
   cocher **J'ai vérifié…**, choisir **Relu · admissible à l'export**, puis
   **Sauvegarder**.

Le résultat attendu est le message **« État : reviewed. Les originaux restent
intacts. »** Le fichier n'est pas téléchargé dans le navigateur : il est écrit
directement dans le dossier du corpus. Chaque sauvegarde crée une révision
immuable. Seule la dernière révision de chaque objet compte pour l'export.

« Relu » signifie qu'une personne a effectué cette vérification ; ce n'est pas
une certification automatique ni une relecture indépendante. Si possible,
faire relire un échantillon difficile par une seconde personne et nous noter
les désaccords. L'outil ne prétend pas que ce second contrôle a eu lieu.

### E. Passer à un autre objet

Dans **Objet existant**, sélectionner « Nouvel objet » pour le deuxième sujet
de la photo. Une personne = une instance ; trois personnes = trois objets,
même si le futur préfiltre pourra réunir leurs masques. Sauvegarder chaque objet.

Changer une limite ou une intention remet l'objet en brouillon et retire sa
confirmation : il faut le vérifier de nouveau. Au changement de photo, les
gestes non sauvegardés sont enregistrés comme **brouillon**, pas comme masque
relu. Fermer le navigateur avec des modifications déclenche un avertissement.

## 6. Vérifier toute une catégorie dans une photo

Cette étape prépare la détection automatique. Pour une sélection au clic, nous
pouvons annoter une seule personne. Pour apprendre à trouver **les personnes**,
une personne oubliée ne doit pas devenir un faux exemple « il n'y a personne ».

1. Sauvegarder tous les objets de la photo.
2. Descendre dans **Corpus · inventaire de la photo**.
3. Cocher **Personne** seulement si toutes les personnes visibles sont annotées
   et relues, ou si vous avez inspecté la photo et confirmé leur absence.
4. Faire de même pour Animal, Ciel ou les autres catégories que vous avez
   effectivement vérifiées. Une catégorie décochée signifie **non vérifiée**.
5. Indiquer l'auteur, cocher la confirmation de revue de toute la photo, puis
   **Enregistrer l'inventaire de cette photo**.

Exemple : une photo contient deux personnes et un chien. Si les deux personnes
sont annotées et relues, mais pas le chien, vous pouvez cocher Personne ;
laisser Animal décoché. Ne pas sélectionner Animal simplement parce que vous
avez remarqué le chien : cette case signifie que son annotation est exhaustive.

Les photos sans personne ou sans animal sont également utiles : après contrôle,
cocher la catégorie absente. Aucun faux masque vide n'est nécessaire. L'export
conserve cette absence vérifiée avec l'image.

Toute révision ou ajout d'objet après cet inventaire l'invalide automatiquement.
Cela évite qu'un inventaire ancien continue d'autoriser des données devenues
incomplètes. Refaire la vérification quand l'annotation de la photo est terminée.

## 7. Préparer le préfiltre « arrière-plan »

L'arrière-plan n'est pas une catégorie d'objet universelle : le fond d'une
personne peut contenir d'autres personnes, un bâtiment et du ciel.

Dans l'inventaire, cocher le ou les **sujets principaux** parmi les objets
relus. Le contrat est : fond = complément de l'union de ces sujets, en excluant
les pixels incertains. Exemple : pour un couple, cocher les deux personnes si
elles forment ensemble le sujet principal. Pour une seule personne au milieu
d'un groupe, ne cocher que celle-ci si c'est votre intention.

L'export enregistre les identifiants de ces sujets ; il **ne génère pas encore
un fichier de masque de fond ni un réseau qui devine le sujet principal**.
Les exemples serviront à définir et qualifier ce comportement. Sans sujet
principal désigné, aucun fond n'est présumé correct par défaut.

## 8. Raccourcis et gestes

| Action | Geste / raccourci |
| --- | --- |
| Contour à remplir | **G**, puis clics autour du sujet |
| Fermer le contour | **Entrée**, au moins trois points |
| Annuler le contour en cours | **Échap** |
| Pinceau objet | **F**, puis cliquer-glisser |
| Effacer / fond | **B**, puis cliquer-glisser |
| Bord incertain | **U**, puis cliquer-glisser |
| Clic positif / négatif | **P** / **N**, puis clic |
| Déplacer la photo zoomée | **V**, puis cliquer-glisser |
| Annuler un geste / dernier sommet | **Ctrl+Z** |
| Sauvegarder | **Ctrl+S** |
| Ajuster / inspecter les pixels | Boutons **Ajuster**, **100 %**, **+**, **−** |

Les lettres ne changent pas l'outil lorsque vous écrivez dans un champ texte.
Le champ de rayon règle la taille du pinceau relativement au grand côté de la
photo. Un grand rayon accélère l'intérieur ; réduire le rayon pour les limites.

## 9. Exporter et voir où nous en sommes

Cliquer **Afficher la couverture du corpus** pour connaître, par ensemble,
les photos proposées et annotées, les groupes et le nombre de masques relus.
Les compteurs de catégories distinguent les photos et les masques : dix objets
sur une seule photo ne font pas dix scènes différentes.

Cliquer **Exporter les masques relus**. Le message donne le chemin d'un fichier
`corpus-reviewed-v001-….json`, sous le dossier d'annotations. Il contient les
ensembles séparés, les chemins et empreintes des masques, catégories, boîtes
englobantes calculées sur les pixels visibles, provenance et inventaires de photos.

L'export exclut les brouillons et les corrigés non relus. Un masque sans
catégorie peut servir à la segmentation, mais pas à la reconnaissance. Un
objet catégorisé n'est admissible à la détection que si cette catégorie a un
inventaire exhaustif actuel pour sa photo. Les régions non annotées ne sont
pas automatiquement des exemples négatifs de toutes les catégories.

Les boîtes englobantes sont des **dérivés du masque**, pas des annotations
indépendantes prouvant que tous les objets sont présents. Les chevauchements
entre masques doivent être interprétés par la future tâche d'apprentissage ;
l'export ne fabrique pas une carte sémantique complète en comblant les trous.

Après un lot, me prévenir : je lancerai le contrôle des fichiers et des groupes,
la relecture des cas difficiles et le bilan de couverture. **Ne supprimez ni
les annotations ni les images sources** : contrairement aux exports de réglages,
ces photos restent les données d'apprentissage et de validation. Sauvegarder
le catalogue, tout le dossier du corpus et les sources ; les annotations
issues de propositions conservent aussi leur lien vers les essais originaux.
Le corpus conserve une copie de provenance du masque initial et de son JSON
dans `seed-assets` : une révision reste rechargeable même si le dossier des
essais n'est plus monté. Conserver ce sous-dossier avec les annotations.

## 10. Pourquoi les trois ensembles restent séparés

- **Apprentissage** : les images utilisées pour modifier les poids du réseau.
- **Validation** : celles utilisées pour choisir une configuration et un arrêt.
- **Test final** : celles examinées seulement une fois les choix figés pour
  mesurer la généralisation. Ne pas les réutiliser pour corriger les poids.

L'outil verrouille la répartition au catalogue ; il n'y a pas de menu permettant
de déplacer un objet isolé dans un autre ensemble. Les séances déjà vues par
nos essais sont affectées à l'apprentissage. L'ancienne réserve devient le
test, et ses propositions modèle ne sont pas importables.

**Contrôle encore humain** : même sujet photographié plusieurs jours,
exports ou recadrages similaires, et séances artificiellement séparées.
Les empreintes détectent une copie identique, pas toutes ces ressemblances.
La proposition de répartition actuelle doit donc être auditée avant tout
entraînement. L'export affiche cette limite et ne déclare pas le banc qualifié.

## 11. Ce que je vous demande en premier

1. **Commencer par 12 à 20 photos d'apprentissage**, pas par les 120.
2. Préparer 25 à 40 masques : quelques objets simples, deux ou trois personnes,
   du ciel et de l'eau, un bâtiment et une zone difficile comme la cascade.
3. Utiliser des intentions précises et corriger au zoom. Marquer l'incertitude
   au lieu de deviner les bords impossibles.
4. Relire puis sauvegarder les objets. Sur quelques photos, vérifier aussi
   l'inventaire Personne / Animal et désigner le sujet principal si pertinent.
5. Exporter ce petit lot et me signaler les boutons ou consignes peu clairs.

Je vérifierai alors que le format répond aux besoins et que deux personnes
comprennent la même chose derrière les consignes. Ensuite seulement, nous
étendrons vers 120 photos, rechercherons les animaux ou scènes manquants et
préparerons la qualification du banc avant un premier apprentissage.

## 12. Reproduire le démarrage technique

Ce passage est destiné à la maintenance ; le lanceur suffit pour l'utilisation.
Depuis le worktree, avec l'environnement Python de B5 :

```powershell
build-patch_detection/venv/Scripts/python.exe tests/prepare_segmentation_corpus.py `
  build-patch_detection/annotation-catalog-v002.json `
  build-patch_detection/received-human-manifest-v001.json `
  <nouveau-chemin-catalogue.json> `
  --assistant-catalog <nouveau-catalogue-assistant-sans-test.json>

powershell.exe -NoProfile -ExecutionPolicy Bypass `
  -File tests/start_segmentation_bench.ps1 -Mode corpus `
  -Catalog <catalogue.json> -OutputDirectory <dossier-annotations-corpus> `
  -ReviewDirectory <dossier-essais-SAM> -OpenBrowser
```

La préparation refuse d'écraser un catalogue existant. Le bouton d'actualisation
relit les essais SAM sans redémarrer le serveur. Le lanceur réutilise un
serveur existant pour le même catalogue et les mêmes dossiers ; aucun autre
serveur d'annotation n'est arrêté automatiquement.
Après une mise à jour du prototype, rouvrir le lanceur : une ancienne page
déjà ouverte peut rester liée à un ancien service. Le lanceur vérifie aussi
l'empreinte du code serveur avant de proposer sa réutilisation.

`tests/import_segmentation_references.py` reprend les références manuelles
terminées dans un nouveau corpus : vérification des empreintes et du rejeu
exact des gestes, copie en brouillon et conservation de la provenance. Un
objet déjà présent est laissé intact ; relancer l'import ne remet pas une
annotation corrigée en brouillon et ne l'écrase pas.

## 13. Préannotations déléguées à l'IA — 17 novembre 2026

Un quatrième état, **Préannoté IA · à relire**, distingue les propositions
préparées en autonomie. Il ne coche pas la vérification humaine, n'attribue
pas de nom de relecteur et reste exclu de l'export des références. Une sélection
préparée par IA doit suivre le même contrôle au zoom avant de passer à « Relu ».

La demande porte sur les séries RAW de
`colorimétrie/protocole/100EOSR6` : 159 fichiers canoniques de 6V1A9425 à
6V1A9616 et 336 de 6V1A0278 à 6V1A0643. La variante 6V1A0390-2 est conservée
comme apparentée, pas comptée comme scène indépendante. Un premier lot de
calage de douze photos est préparé avant propagation des consignes.

### Conventions de ce lot

- **Personnes** : une instance par personne visible, y compris les personnes
  coupées par le cadre. Cheveux, vêtements et chaussures/chaussons inclus ;
  parties cachées non reconstruites. Les équipements portés sont inclus
  provisoirement et signalés dans l'étendue. Si plusieurs bras hors cadre
  peuvent appartenir à une ou plusieurs personnes, l'attribution est à confirmer.
- **Prises** : propositions individuelles, excluant les personnes, les vis,
  les trous et les marquages. Les grands volumes sont inclus provisoirement
  parmi les prises/volumes, avec leur intention explicite.
- **Murs avec prises** : régions comprenant leurs prises visibles, moins les
  personnes. Le chevauchement entre une prise et cette région est intentionnel :
  ce ne sont pas des classes de pixels mutuellement exclusives.
- **Sol et tapis** : distinguer le support dur réellement visible du tapis de
  réception. Le revêtement gris de la salle est proposé comme tapis, à confirmer
  si sa nature est ambiguë. Ne pas fabriquer un masque de sol caché sous un tapis.
- **Chiens** : une instance par chien, corps visible, oreilles, pattes et queue
  comprise ; harnais porté inclus provisoirement, laisse hors du corps exclue.
- **Ciel et mer** : uniquement là où visibles, sans inventer de zone derrière
  le rocher. Mer est une sous-catégorie d'Eau ; Chien d'Animal ; Arbre et Fleur
  de Végétation. Vérifier Animal doit aussi couvrir les chiens annotés.
- **Arbres, fleurs, rochers** : annoter ce qui se distingue effectivement. Une
  face de roche continue peut être une région ; une fissure ne suffit pas à
  inventer un nouvel objet physique. L'absence de proposition ne certifie pas
  l'absence de cette catégorie.
- **Arrière-plan** : proposition relative au complément des personnes/chiens
  désignés, conservée sans catégorie sémantique fixe. Après correction d'un
  sujet, revoir le complément ; il ne doit pas devenir une référence incohérente
  avec ce sujet. Sans sujet principal évident, signaler l'ambiguïté.

Les PNG neutres pleine définition sont conservés avec empreinte du RAW,
empreinte de l'exécutable IPR et réglages appliqués. Les fichiers RAW et leurs
sidecars ne sont ni retouchés ni écrasés. Les propositions SAM et les régions
dessinées par IA conservent leur méthode, leurs points/cadres, les soustractions
de personnes et les limites de résolution. Pas de détecteur sémantique entraîné
ajouté : la classe est proposée par lecture visuelle de l'IA, le contour par
SAM ou par un tracé explicite suivant le cas.

Ce premier lot ne certifie ni l'exhaustivité des petites prises, ni la précision
des bords. Un résultat vide, un point incompatible ou une exclusion manquante
est enregistré comme difficulté à reprendre, pas remplacé par une fausse vérité.
Les masques ont une taille de fichier égale à la source, mais l'aide initiale
est calculée au plus à 1 024 pixels : l'agrandissement n'invente aucun détail.
Leur nombre ne remplace pas la diversité des séances : des centaines de photos
de deux séances ne sont pas autant de scènes indépendantes.

### Ouvrir et relire le lot préparé

Dans `build-patch_detection`, ouvrir `Start-B5-Preannotations.cmd` pour la
galerie locale de consultation. Choisir une photo puis un nom dans la liste
affiche le masque correspondant, superposé en cyan. « Voir uniquement la photo »
permet de comparer avec la photo. Cette galerie ne sauvegarde aucune correction.

Pour corriger, ouvrir `Start-B5-Corpus.cmd`, sélectionner la même photo et
recharger l'objet par son nom. Vérifier d'abord son identité et son étendue,
puis ses contours au zoom : cheveux, doigts, chaussures portées, trous entre
les membres et parties occultées. Corriger avec les outils décrits plus haut,
compléter catégorie et difficulté, puis seulement déclarer la relecture humaine.
L'état « Préannoté IA » reste exclu de l'export tant que cette étape manque.
Les sept anciens brouillons manuels restent distincts des propositions IA.

Le catalogue courant de ce lot est `catalog-v003.json`, dans
`tests/image/training-corpus/b5`. Il référence 119 fichiers rendus pour
118 prises identifiées. Le JPEG et le PNG de 6V1A0278 proviennent d'une même
prise : l'interface signale le rendu alternatif, les deux restent en validation
et ne comptent pas comme deux observations indépendantes. Les images d'une
même séance et d'un même boîtier gardent leur ensemble initial. Le catalogue
de l'assistant SAM exclut le test final et les rendus alternatifs.

Ne pas certifier l'inventaire d'une photo parce que plusieurs masques sont
proposés : rechercher aussi les personnes petites ou coupées et les prises
oubliées. L'inventaire exhaustif est une action séparée, réservée aux classes
effectivement vérifiées. Les arbres absents des propositions ne sont pas des
exemples négatifs certifiés. Les fragments humains et les équipements portés
signalés comme ambigus demandent une décision avant validation.

Si un masque de personne est corrigé, vérifier ensuite les prises, le mur,
la mer ou l'arrière-plan qui utilisaient cette personne comme exclusion.
Leurs anciennes soustractions ne sont pas recalculées par une simple retouche
de l'objet parent. Le journal conserve les points et exclusions de chaque
version ; il ne garantit pas la cohérence des dépendances après une correction.

Le lot de calage couvre 24 RAW sur les 495 demandés. Les autres fichiers sont
inventoriés avec leurs métadonnées et des planches de repérage, sans prétendre
que ces aperçus constituent des sources d'apprentissage ou des annotations.
La généralisation aux autres photos reste à faire après contrôle de ce lot.
Une rafale proche ne remplace pas une nouvelle scène ou une nouvelle séance.

Correction de galerie du 17 novembre : après mise à jour, recharger la page
avec Ctrl+F5. Un étirement du calque sur les grandes fenêtres est corrigé ;
il ne faut pas déplacer les contours pour compenser cet ancien affichage.
Cela ne corrige pas les regroupements de plusieurs prises dans un même masque.

## 14. Contrôler le réaudit complet du 17 novembre

1. Ouvrir `build-patch_detection/Start-B5-Audit.cmd`. Le tableau contient un
   constat pour chacun des 275 masques du lot initial. Le champ de recherche
   filtre par photo, nom ou défaut. Ce sont les constats de Codex, sans nouvelle
   validation humaine ; « Globalement plausible » n'est pas une certification.
2. Cliquer sur un objet pour ouvrir directement sa sélection dans la galerie.
   Le panneau distingue le constat initial de la dernière proposition. Si
   l'objet a été révisé, **Voir avant correction** affiche l'ancien masque ;
   **Voir la proposition actuelle** revient au nouveau. Les couleurs restent
   identiques pour comparer les contours. **Voir uniquement la photo** masque
   la superposition. Recharger avec Ctrl+F5 si une ancienne page est ouverte.
3. Commencer par **9549 / Mur visible avec prises** : tous les plans du mur,
   y compris le noir à gauche, doivent être compris, mais pas le plafond ni le
   grimpeur. Vérifier spécialement la frontière sombre haute et les chaussures.
4. Comparer **9425 / Prise 02 et Prise 03** : ce sont deux prises rouges
   distinctes, chacune doit avoir son propre masque. Puis **9433 / Prise 10**
   et **9616 / Prise 06 et Prise 11** : le mur, les lettres et logos peints ne
   doivent pas être ajoutés à la prise. Contrôler les ombres et les petits bords.
5. Vérifier **0283 / personne accroupie** : le vêtement tenu ne doit pas devenir
   une partie de son corps. Dans **0295**, la jambe de la personne au chapeau
   doit rester dans sa propre instance. Ces propositions gardent des trous et
   des extrémités imparfaites : elles nécessitent encore une correction.
6. Pour corriger et enregistrer une relecture, ouvrir `Start-B5-Corpus.cmd`,
   choisir la photo et **recharger l'objet existant**. Ne pas créer un second
   objet pour remplacer celui-ci. Compléter les bords, l'étendue et la catégorie
   avant de cocher la vérification humaine. Revoir ensuite les exclusions et le
   fond relatif ; certifier l'inventaire d'une photo est une opération séparée.

Onze objets disposent d'une proposition révisée ; les 264 autres gardent leur
masque initial et leur constat. Les planches de l'audit initial montrent
volontairement les défauts d'origine. Aucun masque n'est effacé et aucun ancien
tracé n'est automatiquement certifié après cette relecture de Codex.

## 15. Contrôler la reprise locale des prises et du tapis de 9440

Ouvrir `build-patch_detection/Start-B5-Reprise-9440.cmd`. La page présente le
prolongement du tapis au fond, puis les liens vers les 31 objets actuels et
quatre planches détaillées. Dans les planches, la source est à gauche et le
masque actuel à droite. Les petites prises sont montrées sur des découpes de
la source native ; cliquer sur une planche permet de la voir plus grande.

Commencer par le tapis : il doit couvrir le premier plan et la partie visible
en retrait à droite du mur, sans recouvrir le mur ni les équipements. Dans la
galerie liée, **Voir avant correction** montre la bande initiale incomplète.
Le raccord précis aux pieds des équipements reste à contrôler.

Pour les prises, vérifier d'abord les deux bleues allongées, les petites prises
blanches et noires, puis les prises sous la main. Les nouveaux noms explicitent
quatre instances auparavant omises. Les cadres et points locaux améliorent la
séparation, mais certains logos, trous et contours sont encore faux. Le panneau
affiche **Constat actuel** pour distinguer ces défauts du constat historique.
Une proposition révisée n'est pas nécessairement une proposition correcte.

La grille native évite une perte supplémentaire liée à l'aperçu ; elle ne crée
pas de détails absents du modèle ou de la photo. Utiliser le prototype de corpus
pour les corrections au pixel et la relecture humaine. Le mur, la personne et
le volume gris haut droit ne sont pas révisés par ce pilote. La galerie propose
maintenant 279 objets ; le tableau de l'audit initial conserve ses 275 constats
historiques. Les autres photos ne sont pas automatiquement reprises avant ce
contrôle de la méthode sur 9440.


## 16. Contrôler les corrections détaillées de 9440

`Start-B5-Reprise-9440.cmd` ouvre maintenant les corrections demandées après le
premier pilote. Chaque vue présente **source / avant / proposition actuelle** ;
cliquer sur l'image l'agrandit. Vérifier les nouvelles instances **03 bis** et
**14 bis** séparément : chacune doit désigner une seule prise, sans partager ses
pixels avec sa voisine. Les deux étiquettes sous la paire bleue ne sont pas des
prises ; la goutte sous 07 ou 19 doit également rester hors sélection.

Vérifier ensuite les quatre ouvertures de 05/06/08/11, la base de la noire 20,
le rouge visible sous la main et en bas à gauche de 21. Une vue supplémentaire
montre la petite correction de frontière du masque de la personne sous la main.
Ne pas demander au masque de dessiner la partie cachée par les doigts.

Pour le tapis, suivre toute la jonction avec le pied du mur au premier plan,
puis la zone visible en retrait à droite. Le mur doit rester exclu même lorsque
sa base est courbe. Les prises 05 et 08 restent signalées comme imparfaites sur
leur contour extérieur : l'ouverture corrigée ne vaut pas validation de l'objet.

La photo compte 33 objets et le lot 281. Les nombres du chapitre précédent
restent ceux du premier pilote. Le contrôle actuel ne couvre pas automatiquement
les autres photos. Recharger la galerie avec **Ctrl+F5**. Après contrôle, corriger
ou accepter chaque objet dans le prototype de corpus existant ; aucune de ces
révisions IA n'est automatiquement validée pour apprendre.


## 17. Reprise suivante : contours des prises 05/06/08 de 9440

Le lanceur `Start-B5-Reprise-9440.cmd` ouvre la dernière reprise, centrée sur ces
trois prises. Comparer le masque précédent du milieu au nouveau tracé de droite.
Les débordements doivent disparaître sans retirer les branches sombres de la
prise ; l'ouverture doit laisser voir le mur sans cyan. Cliquer sur une planche
pour l'agrandir. Les liens conduisent au même objet dans la galerie complète.

Ces contours sont des corrections géométriques de Codex, pas une amélioration
automatique des poids de SAM. Vérifier particulièrement la transition entre
matière sombre et ombre portée. La source est floue à certains bords : ne pas
confondre le contour désormais régulier avec une précision certifiée au pixel.
Le tapis, jugé quasi parfait par l'utilisateur, reste inchangé. La page de la
reprise précédente est conservée comme comparaison historique.


## 18. Relecture de la forme de poignée et reprise manuelle éventuelle

Le dernier contrôle des prises 05/06/08 de 9440 est accessible par
`Start-B5-Reprise-9440.cmd` : source, ancien contour fermé et nouvelle proposition
à échancrure ouverte. Déplier la comparaison avec le JPEG du même RAW pour mieux
lire les volumes, sans considérer ses pixels comme la géométrie du masque.
Vérifier d'abord si cette ouverture et l'exclusion de l'ombre sont correctes, puis
le bas du pied gauche et les faces sombres. Ces points restent proposés par Codex.

Si le tracé reste faux, ouvrir `Start-B5-Corpus.cmd`, choisir **6V1A9440**, puis
**Objet existant → Prise 05**, 06 ou 08. Ne pas créer un doublon. Zoomer avec **+**
ou **100 %** ; **V** permet de déplacer la vue, **F** d'ajouter la matière, **B**
d'effacer le fond et **U** de laisser un bord incertain. Corriger puis
**Sauvegarder**. Utiliser **Corrigé · à relire** pour conserver un travail en
cours ; **Relu** demande la confirmation humaine explicite. Un seul bon tracé de
poignée peut déjà clarifier la consigne ; les trois devront être relues pour
servir de références. Aucune correction ne lance un entraînement automatiquement.


## 19. Transmettre un tracé sans l'exporter comme référence validée

Pour transmettre un travail en cours, cliquer sur **Fermer et sauvegarder en
brouillon**. Avec au moins trois points, le contour est fermé puis enregistré.
Un contour de seulement un ou deux points reste affiché et demande d'être
complété. Le message indique la révision et le chemin enregistré ; cette
sauvegarde suffit à l'analyse locale. Elle ne coche pas la validation humaine.

**Exporter les masques relus** est une autre opération : elle refuse un corpus
sans objet relu ni absence de catégorie vérifiée. Ce message ne signifie pas
que la sauvegarde d'un brouillon a échoué. Ne pas cocher la relecture simplement
pour contourner ce refus. Pour retrouver le travail, recharger la photo puis
l'**Objet existant** concerné.

En cas d'attente réseau, la requête est interrompue après 30 secondes et les
commandes sont libérées. Le tracé reste dans la page. Si le serveur a pu enregistrer
avant l'interruption, vérifier la dernière révision avant de recommencer. Si le
message annonce une révision enregistrée mais une liste non actualisée, le fichier
est conservé. Éviter de recharger un onglet avec des gestes encore non enregistrés.


## 20. Contrôler la 08 reprise à partir de votre contour 05

`Start-B5-Reprise-9440.cmd` ouvre la dernière comparaison, centrée sur la **08,
sous la 05 à gauche du mur**. La source est à gauche, l'ancienne proposition au
centre et la proposition guidée à droite. Cliquer sur la planche pour l'agrandir.
Les sections dépliables permettent de revoir votre tracé 05 et de localiser la
08 sur la photo entière. La galerie liée permet aussi la bascule avant/après.

Vérifier l'arrondi et la largeur du pied gauche, son bord inférieur avec l'ombre
portée et l'échancrure sous la barre. La forme du guide a été adaptée à cette
prise : l'acceptation de votre 05 ne vaut pas acceptation automatique de la 08.
Vos tracés d'origine et le tapis n'ont pas changé. Le nouveau masque reste une
proposition IA à relire ; aucun apprentissage n'est lancé. Si le résultat ne
convient pas, corriger l'objet existant **Prise 08**, plutôt que le brouillon
manuel qui groupe vos trois autres contours.


## 21. État après votre relecture de 9440

Le lanceur `Start-B5-Reprise-9440.cmd` ouvre désormais le bilan du 18 novembre :
**29 objets relus**, soit 28 prises/volumes et le tapis. Les liens affichent les
derniers masques et leur véritable état ; les anciens commentaires de Codex sont
présentés comme historiques. Vos pixels ne sont pas modifiés.

Il reste quatre objets individuels :

- **Prise 08** : corrigée, en attente de confirmation humaine. Si elle convient,
  recharger l'objet, vérifier l'étendue et l'auteur, choisir **Relu**, cocher la
  confirmation puis sauvegarder. Il n'est pas demandé de refaire le tracé.
- **Prise bleue gauche de la paire haute** : la dernière révision est un brouillon.
- **Mur avec prises** et **Personne 1 au bas du mur** : préannotations non relues.

L'ancien brouillon groupant les trois poignées reste un exemple historique,
hors export. Inutile de le valider comme une seule prise ; les instances 05/06/09
ont leurs propres références relues. L'export contient seulement les 29 objets
acceptés. Ne cocher l'inventaire exhaustif d'une catégorie qu'après vérification
de tous ses objets sur la photo. Ces références viennent d'une seule scène :
il faudra d'autres images et séances avant de qualifier le banc d'apprentissage.


## 22. Retirer un ancien guide sans refaire le contour

Sous **Définir les clics à comparer**, chaque clic apparaît avec son signe et sa
position. Le bouton **Retirer** enlève uniquement ce clic ; il ne modifie pas les
pixels du contour. **Annuler / Ctrl+Z** peut restaurer le dernier clic retiré.
Si le seul positif est retiré, ajouter un nouveau **P** dans l'objet avant de
valider. Un négatif doit rester dans le fond, hors zone incertaine.

Sauvegarder puis confirmer la relecture comme d'habitude. Une édition de guides
remet la validation en brouillon pour permettre le contrôle des nouveaux clics,
même lorsque les pixels du masque restent identiques. Si une réparation a été
faite depuis le disque, recharger l'objet sauvegardé avant de valider : un onglet
ancien peut encore contenir les guides précédents en mémoire.


## 23. Prochain lot de relecture — 18 novembre 2026

Les 32 masques relus actuels viennent d’une seule photo. Il faut d’autres séances
avant un premier apprentissage comparatif. Aucune nouvelle prise n’est nécessaire
pour le petit lot suivant, déjà présent dans le catalogue :

| Photo à sélectionner dans l’annotateur | Action précise | Partition conservée |
| --- | --- | --- |
| IMG_4330.JPG | Relire la prise tracée et sa catégorie ; une instance physique. | Apprentissage |
| IMG_5870.JPG | Relire le ciel, horizon et limites visibles. | Apprentissage |
| IMG_5882.JPG | Relire l’arbre tracé ; préciser l’arbre ou le groupe visé, pas tout le massif. | Apprentissage |
| IMG_3875.JPG | Compléter la personne centrale entière visible : cheveux, vêtements, bras et chaussures ; exclure les voisins. Le vieux tracé peut ne couvrir que le vêtement. | Apprentissage |
| 6V1A0278.png | Relire le chien entier visible, sans laisse ni rocher. | Validation |
| 6V1A0435.png | Relire la personne sous le rocher, sans englober la roche. | Validation |

Pour chaque objet : charger la photo et son objet existant, corriger le masque,
fermer le contour, vérifier les guides positifs dans l’objet et négatifs dehors,
puis choisir **Relu**, indiquer l’auteur, cocher la confirmation et sauvegarder.
Les anciens exemples manuels n’ont pas été validés automatiquement. Ne pas
confirmer une catégorie exhaustive sans vérifier toutes ses instances dans la photo.
Ne pas déplacer une photo d’une partition à l’autre pour augmenter les effectifs.
Les deux validations appartiennent à la même séance : elles comptent pour un groupe.

Terminer également la grande bleue de 9440 si son contour convient : l’ancien
clic invalide a été retiré, aucun trait n’est à refaire. Le groupe historique des
trois poignées reste un guide, pas un objet individuel à réapprouver.
Le [lot figé](../raw/b5-next-review-queue-v001-20261118T133011Z.json) donne les identifiants exacts.
Six photos sont un complément pratique, pas une garantie de suffisance pour un
modèle généraliste. L’objectif de diversité indiqué plus haut reste à atteindre.
Le bilan des sorties SAM, distinctes de vos tracés, se trouve dans
`build-patch_detection/autonomy-20261118/report/index.html`.


## 24. Premier lot pour le candidat convolutif — 18 novembre 2026

**Répartition du travail :** Codex prépare le réseau, les essais techniques,
l’identification des cibles et les audits ; l’utilisateur trace ou corrige puis
confirme les contours de référence. Les défauts observés sur les prises ne
permettent pas de certifier leurs pixels automatiquement. Les brouillons
existants restent utilisables comme point de départ, sans être approuvés par IA.
Aucun masque utilisateur n’a été remplacé pour constituer ce lot.

Une « sélection » signifie ici **un masque d’objet complet**, pas un clic.
Ajouter au moins un clic positif dans chaque objet pour le comparer ; les clics
négatifs éventuels restent dans le fond.

Le premier lot comporte **12 photos / 27 masques à relire** : 15 sur sept photos
d’apprentissage, 12 sur cinq photos de validation. Ce sont respectivement sept
et quatre groupes séance/boîtier ; les deux photos 0278 et 0435 partagent un groupe.
Avec les 32 références de 9440, cela donnerait 59 masques sur 13 photos, sous
réserve de ne pas compter deux fois un objet déjà annoté. La grande bleue de 9440
reste une confirmation supplémentaire, non comprise dans ces 27.
Ce lot permet de préparer un pilote, pas de qualifier un modèle généraliste.
La cible ultérieure d’environ 120 photos et au moins 240 masques reste un ordre
de grandeur de collecte, sans garantie d’apprentissage.

| Photo existante | Nombre de masques | Cibles distinctes | Partition |
| --- | ---: | --- | --- |
| IMG_4330.JPG | 4 | Personne centrale en noir ; Grand volume gris central ; Grande prise verte basse ; Prise noire sous le pied droit | Apprentissage |
| IMG_5870.JPG | 1 | Ciel | Apprentissage |
| IMG_5882.JPG | 2 | Ciel ; Cascade principale | Apprentissage |
| IMG_3875.JPG | 3 | Personne debout ÃƒÂ  gauche ; Personne debout au centre ; Personne debout ÃƒÂ  droite | Apprentissage |
| 6V1A0278.png | 2 | Chien ; Grand bloc clair ÃƒÂ  gauche | Validation |
| 6V1A0435.png | 2 | Grimpeur ; Tapis bleu | Validation |
| IMG_4446.JPG | 2 | Personne au premier plan ; Lunettes | Apprentissage |
| 6V1A0025.jpg | 1 | Grappe de fleurs violettes | Apprentissage |
| 6V1A0770.jpg | 2 | Personne bouclÃƒÂ©e devant ; Personne derriÃƒÂ¨re ÃƒÂ  gauche | Apprentissage |
| 6V1A8983.jpg | 2 | Ciel ; Grande balle de paille au premier plan | Validation |
| 6V1A9240.jpg | 4 | Personne au premier plan ; Grand volume vert ; Prise rouge ÃƒÂ  gauche ; Volume gris sous la prise rouge | Validation |
| IMG_6556.jpg | 2 | Ciel au coucher du soleil ; Mer | Validation |

Les [instructions figées par objet](../raw/b5-conv-annotation-plan-v002-20261118T221501Z.json)
décrivent les inclusions, exclusions, catégories et identifiants. Le plan v002
remplace le v001 : « lunettes » et « balle de paille » utilisent la catégorie
**Autre objet**, déjà disponible dans l’annotateur. La cascade utilise Eau.
La page illustrée locale est
`build-patch_detection/conv-model-v001/index.html` ; elle montre chaque photo et
ses objets, sans prétendre afficher un nouveau masque entraîné.

Procédure pour chaque ligne :

1. Choisir cette photo dans l’annotateur de corpus habituel, avec le nom exact
   ci-dessus. Ne pas importer un autre rendu depuis un dossier différent.
2. Charger l’objet existant s’il correspond à la cible et le corriger ; sinon
   créer un objet. Un objet par cible, pas un masque regroupant trois personnes.
3. Inclure les faces sombres qui appartiennent matériellement à l’objet ; exclure
   son ombre portée sur un autre support. L’ouverture d’une poignée reste vide.
   Pour les personnes, inclure cheveux, vêtements et chaussures, sans inventer
   les parties cachées. Les zones réellement indécidables restent incertaines.
4. Fermer le contour, contrôler à fort zoom, choisir **Relu**, indiquer l’auteur,
   cocher la confirmation humaine et **Sauvegarder**. Retirer seulement un guide
   devenu faux si celui-ci bloque la sauvegarde ; ne pas effacer tout le tracé.
5. Conserver la partition affichée. Ne pas confirmer « catégorie exhaustive » :
   ce lot ne demande pas toutes les prises ni toutes les personnes des photos.

Quand les 27 cibles sont relues, Codex vérifie correspondance des objets,
empreintes, groupes et proximité des scènes avant de figer un apprentissage.
Des jours différents ne prouvent pas à eux seuls l’indépendance des cadrages ;
une scène dupliquée entre train et validation impose une révision du plan avant
calcul. Aucune photo du test final n’a été ajoutée. Aucune nouvelle prise de vue
n’est nécessaire pour ce lot ; la collecte suivante dépendra du bilan du pilote.


## 25. Lot reçu — 19 novembre 2026

Les masques des douze photos ont été retrouvés et contrôlés techniquement :
**ne pas les refaire**. Avec 9440, 59 références sont retenues pour le premier
pilote, 47 train et 12 validation. L’arrière-plan supplémentaire du chien reste
conservé dans le corpus et hors de ce pilote. Les catégories non renseignées ne
bloquent pas la première segmentation ; elles seront nécessaires plus tard pour
reconnaître les classes et proposer les préfiltres.

Les descriptions de regroupement enregistrées (volume avec prises, grappe avec
parties fanées, deux balles de paille) sont conservées telles quelles et signalées
dans le manifeste ; elles ne sont pas présentées comme les anciennes cibles
strictes. Il n’y a pas de nouvelle série de photos à fournir pour le contrôle
technique suivant. La grande bleue de 9440 reste une confirmation indépendante,
hors des 59 références, sans bloquer ce premier pilote.
Le [bilan de réception](../raw/b5-conv-mask-receipt-v001-20261119T124640Z.json) contient les preuves ;
`build-patch_detection/conv-receipt-20261119/index.html` montre les masques humains
reçus. Le réseau a seulement passé un contrôle technique de 32 pas ; il n’est
pas encore capable d’un découpage qualifié.


## 26. Suivi du premier apprentissage — 19 novembre 2026

Le premier essai CPU est lancé sur deux graines, 1 024 pas chacune. La progression
en direct se trouve dans
`build-patch_detection/conv-cpu-pilot-20261119/seed-<graine>-<horodatage>/progress.json`.
Ce fichier de suivi peut changer ; seules les preuves JSON finales versionnées
font autorité sur le résultat. Ne pas relancer les mêmes plans tant que ces
calculs tournent. Le test final n’est pas utilisé.

Pour interrompre proprement la campagne, créer le fichier
`build-patch_detection/conv-cpu-pilot-20261119/cancel.flag` : le programme l’observe
avant le prochain pas, sauvegarde son état et marque le résultat incomplet ;
la chaîne ne démarre pas la graine suivante. Il ne faut pas supprimer ce fichier
avant d’avoir confirmé la fin des processus concernés.

L’environnement CUDA distinct est prêt pour des essais ultérieurs avec le même
programme et une nouvelle configuration `device: cuda` :

```powershell
build-patch_detection/venv-cuda/Scripts/python.exe tests/study_conv_segmentation.py <nouveau-plan.json> <nouveau-resultat.json>
```

Ne pas changer seulement le nom du matériel dans un plan déjà figé ou écraser
un résultat existant. La concordance stricte des gradients FP32 CPU/GPU n’est pas
validée ; les calculs sont fonctionnels, mais leurs trajectoires ne sont pas
présentées comme identiques. Le pilote CPU en cours demeure sur CPU. Aucun nouveau
travail d’annotation n’est nécessaire pour cet essai.


## 27. Lire les résultats du premier pilote — 19 novembre 2026

Les deux apprentissages sont terminés. Tu peux ouvrir
`build-patch_detection/conv-cpu-pilot-20261119/Start-B5-Resultats-CPU.cmd`
ou sa page `review-20261119T134305Z/index.html`.

Dans chaque planche, de gauche à droite : **photo, ton masque relu, sortie CNN
1729, sortie CNN 2718, puis témoin SAM pour la validation**. Le cyan indique
l’intérieur sélectionné. Les sorties CNN sont affichées sans retouche ; elles
ne correspondent pas à une nouvelle version de tes annotations. Les images sont
des aperçus à 512 pixels avec marges ; elles ne permettent pas de valider un
contour en pleine définition. Commencer par les douze objets de validation.

Le prototype n’est pas retenu. La principale direction de travail est de permettre
au clic de guider toute la silhouette, plutôt qu’une portion proche. Il n’est pas
nécessaire de refaire le lot pour cette étude de conception. Les annotations sont
conservées et restent utilisables. Le [rapport](../analyses/analyse-detection.md)
et sa synthèse JSON donnent les résultats et limites, sans prétendre que ces
quelques photos constituent un banc généraliste qualifié.


## 28. Nouveau guidage global : état des essais — 19 novembre 2026

La recommandation est codée dans le prototype v002. Le réseau reçoit une description
globale de la zone cliquée en plus des guides locaux et peut apprendre à sélectionner
une grande forme jusqu’à son extrémité éloignée. Le contrôle synthétique passe
sur deux graines avec tous les clics respectés. Les dessins sont des exemples
artificiels à vérité connue ; ils ne représentent pas tes photos.

Les deux apprentissages photographiques GPU de 1 024 pas sont également terminés.
Leurs scores restent insuffisants : aucun modèle n’est proposé pour une validation
visuelle dans IPR. Tes tracés restent conservés et utilisables ; il n’est pas
nécessaire de les refaire pour le prochain diagnostic d’apprentissage sur train.
Le lot de validation reste un lot de développement déjà observé, pas un test final.

Le bilan est dans
`build-patch_detection/global-prompt-v002-20261119/review/index.html`,
avec le lanceur `Start-B5-Global-Prompt.cmd`. Les critères du contrôle synthétique
et les résultats photographiques y sont séparés. Les éventuels prochains runs de
cette campagne utilisent `cancel-photo.flag` dans ce dossier parent pour annulation
propre ; les runs de cette étape sont clos, il n’y a rien à interrompre.


## 29. Diagnostic train et reprise après coupure — 19 novembre 2026

Le petit contrôle sur les deux personnes latérales de IMG_3875 est terminé : IoU
moyenne 0,984/0,989, chaque cible au-dessus de 0,95. Il vérifie une capacité
d'ajustement de deux cibles guidées, pas la qualité sur une nouvelle photo.
Les annotations d'origine restent inchangées.

Les sauvegardes `resume-a.pt` et `resume-b.pt` alternent toutes les 128 étapes.
Un verrou exclut les écrivains concurrents ; le programme reprend un slot valide
avec le même plan, les mêmes sources, le modèle, Adam et les RNG. Une reprise
utilise `--resume` et un **nouveau chemin de résultat JSON canonique**, sans
écraser le résultat ou un checkpoint final. Un fichier résultat tronqué doit
être conservé et signalé, pas assimilé à une preuve complète.

## 30. Essai prolongé — 19 novembre 2026

Les deux essais 8 192 pas, 512 × 512, batch de 2 sont terminés en 1 h 34 cumulée.
Le train s'améliore mais la validation reste faible : 0,186/0,263. Avec le tirage
par photo, chacun des 32 masques d'escalade ne reçoit que 64 présentations.
Le détail est dans le rapport et ses mémoires JSON.

## 31. Rééquilibrage court — 19 novembre 2026

Quatre continuations de 1 024 pas comparent un témoin photo et un mélange photo/objet,
pour les deux graines. Les mêmes parents, poids et états Adam sont utilisés.
Le mélange donne 25–26 présentations par prise contre 8 pour le témoin ; il passe
le critère train fixé avant lancement. Les IoU d'escalade passent de 50,1 à 56,3 %
et de 54,7 à 73,1 %, dans la marge fixée pour les autres photos. Cela ne qualifie
pas le modèle ; aucune nouvelle annotation n'est demandée pour ce contrôle.

## 32. Taux réduit et géométrie — 19 novembre 2026

Les quatre continuations suivantes sont terminées. Réduire le taux seul améliore
le train sans améliorer la validation. Miroir horizontal et petites translations,
appliqués ensemble au RGB, masque et clics, donnent 18,0 %/32,1 % en validation
contre 13,8 %/22,7 % au même taux sans transformation. Les cinq photos de validation
restent un lot de développement déjà observé, pas un test indépendant.

Les transformations portent sur des copies train ; elles ne changent ni tes
tracés ni tes sources. Le remplissage est inconnu et ne participe pas à la perte.
Le champ effectif `augmentation_mode` et les traces par exemple font foi ; un
erratum conserve l'explication d'un texte `augmentation: none` copié à tort.

## 33. Continuation nocturne — 19 novembre 2026

L'utilisateur autorise dix heures au maximum pour les deux graines. Chaque run
prévoit 40 960 pas supplémentaires depuis son parent avec géométrie, en 512 × 512,
batch de 2, Adam à 0,0001 et tirage mixte. Aucun choix de seule graine favorable.
Les sauvegardes alternées restent toutes les 128 étapes ; les anciens checkpoints
et annotations sont conservés. Aucun nouveau masque utilisateur n'est requis
pour lancer cette expérience, qui ne constitue pas une qualification.

Le chemin du suivi est `build-patch_detection/overnight-current.txt`.
`runner-status.json` distingue graine active et graine suivante, chaque journal
porte sa graine et `progress.json` donne les étapes terminées. Créer `cancel.flag`
dans le dossier parent demande l'arrêt propre et empêche le lancement suivant.
La commande de reprise est `tests/study_conv_duration.py <plan> <nouveau-resultat.json>
--resume`, avec les sources gelées et l'échéance d'origine toujours applicable.

Arrêt global au plus tard le **20 novembre à 09 h 06, heure de Paris**, évaluations
comprises. Limites : RAM globale < 92 %, processus ≤ 3 Gio, CUDA alloué ≤ 4 Gio.
Aucune veille automatique n'est programmée. SAM et le moteur IPR ne sont pas
modifiés par cette campagne. Les résultats seront analysés après clôture ; une
éventuelle interruption sera déclarée comme telle.


La campagne nocturne est terminée le 20 novembre à 07 h 21 (Paris), après 8 h 14.
Les deux graines ont achevé 40 960 pas supplémentaires sans erreur. Les masques
connus sont bien appris (97,9 %/97,1 % de moyenne par photo), mais la validation
reste proche du départ (17,3 %/32,6 %). Aucun modèle n'est prêt pour IPR et aucun
nouvel apprentissage n'est lancé. Les sources, tracés, checkpoints et preuves
sont conservés. Avant une autre campagne, la direction recommandée est celle
d'un préentraînement et d'un corpus plus diversifié, avec une qualification
indépendante ; le détail et les limites sont dans le rapport de détection.


## 34. Suite après la campagne nocturne — préparation du 20 novembre 2026

**Lot historique remplacé après confirmation des événements : utiliser désormais
la section 35 et `Start-B5-Validation-Transfert.cmd`. Les huit photos du voyage
du 60D ne doivent plus être annotées comme nouvelle validation de ce protocole.**

Le CNN sait ajuster les huit photos connues, mais les nouvelles scènes restent
mal segmentées. On prépare d'abord l'adaptation de SAM déjà préentraîné, puis
la distillation vers notre CNN si elle apporte une solution utile. Aucun nouvel
apprentissage photographique n'est lancé par cette préparation.

### Ce qui est déjà fait

SAM est raccordé à l'environnement GPU isolé, avec les mêmes poids locaux que
les essais précédents. Un précontrôle sur une image artificielle vérifie les
gradients du décodeur, du guidage et des projections haute résolution, sans
optimiseur ni mise à jour de poids. Les vingt photos du test final restent
fermées et aucune annotation existante n'est déplacée ou modifiée.

### Lot proposé pour renouveler la validation

Ces photos sont dans le catalogue mais hors des groupes du pilote CNN. Il faut
encore contrôler leur historique, leurs quasi-doublons et les événements communs
à plusieurs boîtiers : « hors pilote » ne signifie pas « indépendance certifiée ».
Les deux photos d'une même séance ne sont pas deux séances indépendantes.

| Photo à retrouver dans le corpus | Boîtier | Séance déclarée |
| --- | --- | --- |
| IMG_6873.jpg | Canon EOS 60D | 2025-10-05 |
| IMG_6874.jpg | Canon EOS 60D | 2025-10-05 |
| IMG_6906.jpg | Canon EOS 60D | 2025-10-06 |
| IMG_6878-2.jpg | Canon EOS 60D | 2025-10-06 |
| IMG_7329-2.jpg | Canon EOS 60D | 2025-10-12 |
| IMG_7255.jpg | Canon EOS 60D | 2025-10-12 |
| IMG_7678-2.jpg | Canon EOS 60D | 2025-10-15 |
| _MG_7561.jpg | Canon EOS 60D | 2025-10-15 |
| 6V1A0136-2.jpg | Canon EOS R6 Mark III | 2026-08-12 |
| 6V1A0211-2.jpg | Canon EOS R6 Mark III | 2026-08-12 |
| 7Y6A7618.jpg | Canon EOS R7 | 2025-09-13 |
| 7Y6A7089.jpg | Canon EOS R7 | 2025-09-13 |

Le fichier JSON du plan contient les chemins complets et identifiants. Il ne
modifie pas l'affectation du catalogue. Après contrôle des groupes, le premier
objectif est **deux objets par photo : 24 masques**, idéalement trois : **36**.
Ces nombres permettent un premier contrôle, pas une qualification générale.
Si une photo n'offre pas deux cibles claires, ne pas inventer de zone : signaler
le fichier et décrire ce qui est réellement visible. Vérifier la couverture de
nos cas difficiles ; si elle manque, on sélectionnera d'autres séances dans les
photos existantes avant de demander de nouvelles prises.

### Gestes dans l'annotateur existant

1. Ouvrir `build-patch_detection/Start-B5-Corpus.cmd` et retrouver le fichier.
   Ne pas utiliser l'ancienne page de douze cibles déjà apprises comme nouvelle
   validation. Ne pas ouvrir les photos marquées test final.
2. Créer un objet en **mode manuel**, sans importer une proposition du modèle
   que nous allons noter. Choisir une cible visible et décrire son étendue exacte.
   Une personne comprend cheveux, vêtements et chaussures visibles ; ne pas
   reconstituer ce qui est caché. Une poignée conserve ses trous et exclut le mur.
3. Tracer avec **Contour à remplir**, fermer avec **Entrée**, puis corriger avec
   **Pinceau objet** et **Effacer / fond**. Utiliser **Bord incertain** si le pixel
   ne peut pas être attribué ; ne pas suivre une ombre par simple différence de teinte.
4. Ajouter un clic positif dans la cible, loin du bord. Un négatif est facultatif,
   mais doit être dans le fond. Les clics servent au guidage, pas à dessiner le contour.
5. Relire au zoom les trous, les bords et les parties fines. Remplir le nom,
   l'étendue, le relecteur, puis valider avec l'attestation de relecture humaine.
   Sauvegarder chaque objet ; le tracer sans le valider ne crée pas une référence.
6. Exporter les références relues avec l'action déjà utilisée. Si un contour est
   encore ouvert, le fermer avec Entrée ou l'annuler avant sauvegarde. Un message
   de clic incompatible demande de retirer/replacer le guide dans sa vraie zone,
   sans changer un bon masque pour satisfaire un mauvais clic.

Les mêmes outils et règles détaillées des sections précédentes restent valables.
Les catégories peuvent rester « Zone sans catégorie » : ce lot teste le contour,
pas encore la reconnaissance automatique de personnes, ciel ou animaux.

### Enrichissement de l'apprentissage et pseudo-masques

L'inventaire propose aussi 41 photos train supplémentaires, réparties en 21
groupes. Premier objectif manuel de préparation : vingt photos d'au moins dix
groupes, avec deux à quatre objets par photo. Les catégories et difficultés
doivent être réellement présentes, pas déduites des noms de fichiers. Nous
commencerons par les photos déjà disponibles ; aucune nouvelle prise n'est
nécessaire pour préparer ce palier.

La distillation utilisera d'abord un petit lot train d'environ cinquante photos,
quatre à huit requêtes par photo, soit 200–400 propositions. Au moins trente
propositions de dix photos, ainsi que les échecs difficiles retenus, seront
inspectées avant d'étendre vers 500–1 000 photos. Ce sont des objectifs de
planification, pas la promesse qu'ils suffisent pour apprendre un bon modèle.

Un masque produit par SAM reste une **cible d'apprentissage pseudo-annotée**,
jamais une vérité humaine de validation. Les anciens masques humains train restent
des ancrages train ; ils ne deviennent pas rétroactivement un test indépendant.
Les prédictions doivent conserver modèle, empreintes, clics, candidats, score et
méthode de sélection. Les scènes validation/test sont exclues de la génération
train, y compris leurs autres exports et leurs images de rafale apparentées.

Plan canonique : [préparation transfert](../raw/b5-transfer-preparation-plan-v001-20261120T092313Z.json).


## 35. Lot manuel révisé après contrôle des événements — 20 novembre 2026

**Utiliser ce lot à la place des douze photos de la section 34.** Le contrôle
photographique SAM (T1) est terminé : les mises à jour, les repères, le gel des
paramètres et les sauvegardes sont vérifiés. Il ne qualifie pas de nouvelles
scènes. La prochaine étape a besoin de références humaines indépendantes.

### Pourquoi le lot change

L'utilisateur confirme que le voyage du 60D du 5 au 15 octobre 2025 constitue
un seul événement ; les séries du R6 III des 5 et 12 août 2026 sont distinctes.
Le voyage comprend 19 cas du catalogue : neuf déclarés train, huit validation,
deux test. Les deux photos réservées imposent d'écarter **tout cet événement**
du nouveau train et de la nouvelle validation. Les affectations historiques et
les fichiers restent inchangés ; une couche de quarantaine porte la correction.
Aucune des deux sources test n'a été ouverte. Le périmètre réserve ne devient
pas rétroactivement certifié par cette correction.

Huit photos existantes d'autres dates remplacent les huit photos de voyage.
Les quatre autres candidates sont conservées. Les six groupes de cette nouvelle
liste restent à confirmer comme événements distincts ; un contrôle automatique
des identités et ressemblances ne remplace pas le contexte de prise de vue.

### Ouvrir le bon annotateur

Ouvrir **`build-patch_detection/Start-B5-Validation-Transfert.cmd`** dans le
worktree `patch_detection`. Cette vue ne contient que les douze candidates
ci-dessous. Elle réutilise le stockage d'annotations existant, sans effacer les
anciens objets. Les catalogues précédents restent disponibles, mais ne servent
pas à cette nouvelle liste. Les propositions SAM et leur importation restent
désactivées pour ce lot. À la demande de l'utilisateur du 20 novembre, une
assistance visuelle Codex est autorisée : 25 brouillons sont maintenant
disponibles, sans prédiction du modèle SAM évalué. Sélectionner un objet existant
dans la liste des annotations pour charger son masque ; choisir « Nouvel objet »
affiche volontairement une page sans masque.

Les gestes restent ceux décrits aux sections précédentes : contour fermé par
**Entrée**, pinceau objet, effacer/fond pour les trous, incertain pour les pixels
indécidables, puis clic positif à l'intérieur. Conserver l'intention et le nom
de chaque instance ; ajouter un négatif seulement pour une vraie exclusion.

### Cibles proposées — à confirmer avant les prédictions

Ces propositions viennent de la lecture des sources, pas de masques SAM.
Le plan initial visait environ 24 masques ; l'inspection visuelle conduit à
**25 brouillons**, sans obligation d'inventer une cible
pour atteindre un nombre. Si une zone ou une personne n'est pas assez visible,
la signaler et ajuster l'intention avant l'évaluation. Les personnes ne comprennent
que leurs parties visibles ; les régions de mer/ciel excluent les surfaces qui
n'en font pas partie. Les objets parent/enfant ne deviennent pas des classes
exclusives. Le nom de catégorie n'est pas encore une cible de reconnaissance.

| Photo | Proposition d'intention |
| --- | --- |
| 6V1A0136-2.jpg | Ciel ; mer visible, en excluant les silhouettes terrestres. |
| 6V1A0211-2.jpg | Ciel étoilé au-dessus de l’horizon. Une seule cible suffit si le reste est indécidable. |
| 7Y6A7618.jpg | Quatre personnes visibles, séparément, avec leurs seules parties visibles. Choisir les instances avant tout résultat du modèle. |
| 7Y6A7089.jpg | Personne visible au premier plan, vêtements et équipement porté inclus ; ne pas reconstituer les parties cachées. |
| IMG_3951.JPG | Ouvrage/jetée centrale ; mer visible, sans la côte ni les constructions. |
| IMG_3986.JPG | Ouvrage/jetée centrale ; mer visible. Même séance que 3951, pas une observation indépendante supplémentaire. |
| IMG_8002.jpg | Personne visible entière dans le cadre, cheveux et vêtements compris. Ne pas inventer un second objet. |
| IMG_8022.jpg | Personne visible entière dans le cadre. Même événement que 8002. |
| IMG_8109.jpg | Ciel ; silhouette végétale visible. Marquer les franges réellement indécidables en incertain. |
| IMG_8116.jpg | Ciel ; silhouette végétale visible. Les trous entre branches restent du ciel. |
| IMG_8379_DxO.jpg | Quatre personnes visibles séparément ; grande paroi rocheuse. Le sol de galets est laissé à l'annotation humaine : son étendue parmi les rochers et sacs n'est pas assez claire pour un brouillon fiable. |
| IMG_8429_DxO.jpg | Personne visible ; surface rocheuse au premier plan sans la personne. |

Relire chaque masque au zoom, renseigner son étendue et son relecteur, puis le
valider humainement et le sauvegarder. Un simple brouillon ne suffit pas.
Les contours viennent de ma lecture d'aperçus de 1 100 pixels, rasterisés dans
les dimensions natives. Cela ne leur donne pas une précision native : cheveux,
doigts, chaussures, petits ouvrages et limites entre branches demandent une
correction au zoom. Les silhouettes d'arbres utilisent aussi un seuil local de
couleur dans des régions dessinées ; des branches ou du ciel peuvent rester
mal classés. Le vert est l'objet, l'orange l'incertain ; les trous restent exclus.
Les boutons pinceau objet (F), effacer/fond (B), incertain (U) permettent la
correction sans retracer tout le masque. Vérifier aussi le clic positif (P).
Pour valider : état « Relu », auteur de relecture, confirmation explicite,
puis **Sauvegarder**. L'origine IA reste tracée après correction et export ;
elle ne devient pas une référence humaine indépendante.

**Reprise des personnes du 20 novembre.** Après votre revue, les dix personnes
signalées sont maintenant en **r3**, visible dans « Objet existant ». Les deux
portraits sont désormais en r3 après la reprise complémentaire décrite ci-dessous.
Une page de comparaison du premier lot
privée se trouve dans
`build-patch_detection/vision-person-refinement-20261120/feedback-r3/comparaison-r2-r3.html` : photo,
masque r2 et reprise r3 au même recadrage. Ce sont toujours des brouillons IA.
Sur 8379, le vêtement rose foncé et la jambe rose vif sont attribués à la femme
en noir, conformément à votre confirmation. Sur 7618, le dos et le débardeur de
la femme au premier plan sont inclus, la jonction bras/dos est fermée, la jambe
du voisin est exclue. Vérifier ces zones avant de valider le contour entier.
Les dernières reprises complètent notamment les paumes, doigts, oreilles, côtés
des vêtements et membres signalés. La corde de la personne en vêtement fleuri
est exclue. Les dreadlocks utilisent aussi une aide locale de couleur connectée
à la personne, dans une zone dessinée ; elle ne remplace pas votre contrôle des
mèches et des rochers entre elles. Vos retours et leur application sont conservés
dans les JSON canoniques, sans marquer automatiquement ces masques comme relus.
Exporter ensuite les annotations relues avec l'action habituelle. Les masques
de ce lot restent validation ; ne pas les réutiliser comme cibles de distillation.

**Reprise complémentaire depuis IMG_3986, le 20 novembre.** Les dix masques déjà
relus sont conservés. Dix nouvelles propositions sont disponibles : mer et jetée
de 3986 en r2, portraits de 8002 et 8022 en r3, ciel et arbres de 8109 et 8116 en
r2, paroi de 8379 et rocher de 8429 en r2. Les cinq personnes de 8379/8429 restent
à leur récente r3, toujours à relire. La jetée de 3986 désigne uniquement l'ouvrage
fixe ; le bateau rouge et ses antennes sont exclus, conformément à votre choix.
Ouvrir le lanceur habituel et sélectionner l'objet existant à sa dernière
révision. La comparaison source/ancien/nouveau est disponible dans
`build-patch_detection/remaining-annotations-20261120/comparaison.html`.
Les cheveux, branches et limites des rochers ont été repris ; les pixels flous
ou mêlés au fond restent incertains. Les nouveaux masques ne sont pas validés
automatiquement : appliquer la procédure de relecture et de sauvegarde ci-dessus.

**Affinage de vos retouches sur 8109 et 8116.** À votre demande, les bordures
retouchées entre arbres et ciel reçoivent une reprise locale : choisir arbres et
ciel **r4 sur IMG_8109**, arbres **r3** et ciel **r4 sur IMG_8116**. Vos versions
précédentes restent conservées ; les nouvelles propositions sont à relire.
La comparaison avec vos retouches se trouve dans
`build-patch_detection/branch-user-refinement-20261120/comparaison.html`.
Les franges floues restent orange ; elles ne sont pas forcées dans l'objet ou
le ciel. Cette reprise ne concerne pas les autres photos.

**Lot relu et figé le 20 novembre.** Les 25 objets des 12 photos ont maintenant
une révision enregistrée comme relue par `victor`. L'[export figé](../raw/b5-transfer-human-reviewed-v001-20261120T161614Z.json)
sert de référence pour évaluer les modèles. Ne pas utiliser ce lot de validation
comme données d'apprentissage. Aucun autre tracé n'est nécessaire pour mesurer
ces objets ; la déclaration d'exhaustivité de chaque catégorie sur une photo
reste une opération distincte, non faite par la simple validation des masques.

**Lot suivant pour le détourage guidé.** La planche locale
`build-patch_detection/guided-extension-20261121T133846Z/index.html` indique
les cibles et donne les deux lanceurs. Commencer par les six photos
prioritaires d'apprentissage. Chaque objet reçoit un masque précis, un
clic positif, sa catégorie et son étendue, puis l'état **Relu** après
vérification.

Dans le lanceur des gestes de validation, choisir la cible donnée pour
chaque photo. Enregistrer un objet nommé `trace` avec un contour fermé
approximatif, puis un autre nommé `peinture` avec des coups de pinceau qui
couvrent l'essentiel de la cible. **Sauvegarder en brouillon** transmet le
geste. Quelques oublis ou débordements représentent le geste prévu dans IPR.
Le [lot de travail](../raw/b5-guided-cutout-extension-worklist-v001-20261121T133846Z.json)
associe ces gestes aux références précises déjà validées, conservées
séparément.

[Liste et correction canoniques](../raw/b5-transfer-event-safe-worklist-v002-20261120T095244Z.json). Les fichiers complets,
identifiants, empreintes et groupe de chaque photo sont conservés dans ce JSON.
Pas de nouvelle prise nécessaire pour ce palier. Si les nouvelles dates
appartiennent aussi à un événement partagé avec du train/test, le signaler avant
l'apprentissage ; les autres gardes de provenance restent applicables.
