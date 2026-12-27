# Drives, dossiers synchronisés et partages réseau

**État au 10 décembre 2026.** IPR envoie des photos finies vers un serveur
drive-photo ([protocole IPR v1](protocole-ipr-v1.md), [#81](https://github.com/KimntexX/IPR/issues/81)).
Les autres stockages ne sont pas intégrés. Le code de la v1 prévoit seulement
leur arrivée. Les issues [#80](https://github.com/KimntexX/IPR/issues/80) à
[#87](https://github.com/KimntexX/IPR/issues/87) suivent l'intégration, prévue après la v1
([feuille de route stable](roadmap-stable.md), section 9).

Un stockage atteint IPR par l'un des trois chemins suivants.

| Chemin | Exemples | Ce qu'IPR voit | État |
| --- | --- | --- | --- |
| Dossier synchronisé par un client lourd | OneDrive, Dropbox, Google Drive pour ordinateur, iCloud Drive, client Nextcloud | Un dossier local, dont certains fichiers restent en ligne jusqu'à leur ouverture | Préparé (#80) |
| Partage réseau | SMB, NFS, lecteur réseau, chemin UNC | Un dossier, plus lent et qui peut disparaître | Ouvert comme un dossier ; non qualifié (#80) |
| Service par son API | drive-photo, WebDAV, OneDrive, Dropbox, Google Drive, Lightroom | Un compte, des dossiers et des envois | drive-photo livré en envoi (#81) ; autres après la v1 (#82 à #87) |

## Dossiers synchronisés

Le client du service remplace un fichier qu'il garde en ligne par un fichier de
substitution. Lire ce fichier le télécharge entièrement.
[`StorageLocation::keptOnline`](../../src/storage/StorageLocation.h) le reconnaît sans le lire :

- **Windows** : attributs `FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS` et
  `FILE_ATTRIBUTE_RECALL_ON_OPEN` posés par l'API Cloud Files, et
  `FILE_ATTRIBUTE_OFFLINE`.
- **macOS** : indicateur `SF_DATALESS` de `stat`.
- **Linux** : il n'existe pas d'indicateur commun, la fonction répond toujours non.

Deux lectures implicites tiennent compte d'un fichier resté en ligne :

- le ruban affiche la vignette d'attente au lieu de lire la photo
  ([`ThumbnailProvider`](../../src/providers/ThumbnailProvider.cpp)) ;
- le préchargement ignore une photo voisine restée en ligne
  ([`Prefetcher`](../../src/editor/Prefetcher.cpp)).

Ouvrir la photo reste un choix explicite de l'utilisateur et la télécharge. Les tests
`storageLocationTests` et `prefetcherTests` marquent un fichier hors ligne sous Windows.

**Reste à faire (#80) :**

- un indicateur « en ligne » sur la vignette ;
- une ouverture lente ou en échec, avec un délai, un message et une annulation ;
- les compagnons `.ipr` écrits à côté de la photo et synchronisés avec elle, y compris
  les conflits entre deux postes ;
- un essai réel sur OneDrive et sur un partage SMB.

## Services par API

Le module [`src/remote`](../../src/remote) sépare trois éléments :

- **Le fichier de service** décrit le service.
  [`RemoteService::Definition`](../../src/remote/RemoteService.h) porte son identifiant, son
  nom, son adresse, son protocole (`RemoteService::Protocol`) et son authentification
  (`RemoteService::Auth`). IPR refuse un fichier dont le protocole ou l'authentification lui
  sont inconnus. Le [schéma](../../services/ipr-service-v1.schema.json) n'accepte aujourd'hui
  que `ipr-v1` et `token`.
- **Le client** implémente un protocole.
  [`ExportDestination::Client`](../../src/remote/ExportDestination.h) se connecte avec une
  adresse et un jeton, lit le compte, liste les dossiers et envoie un JPEG, avec progression
  et annulation. L'identifiant d'un dossier est un texte opaque, propre au service : UUID pour
  IPR v1, chemin pour WebDAV, identifiant d'élément pour OneDrive ou Google Drive.
- **Le contrôleur d'envoi** gère les comptes.
  [`ExportDestinations`](../../src/remote/ExportDestinations.cpp) les garde dans le coffre du
  système. Il crée un client par protocole, au premier compte qui en a besoin, de sorte que des
  drives de protocoles différents coexistent dans **Édition → Drives**.

**Ajouter un protocole :**

1. Ajouter une valeur à `RemoteService::Protocol` et son nom dans `protocolName`.
2. Écrire la classe client et la créer dans `ExportDestinations::client`.
3. Ouvrir le schéma au nouveau nom, et ajouter un fichier dans `services/` si le service a
   une adresse fixe.
4. Écrire un test avec un faux serveur, sur le modèle de `exportDestinationsTests`.

**Reste à faire :**

- OAuth 2 avec PKCE, via le navigateur du système, pour OneDrive, Dropbox, Google Drive et
  Lightroom. Le jeton de rafraîchissement va au coffre. Il faut une valeur de `Auth` et une
  connexion qui ne prend pas un jeton collé.
- Un envoi par morceaux pour les gros fichiers, que demandent ces services.
- L'import : une interface de lecture (parcourir, télécharger dans un cache) à définir avec le
  panneau Sources ([#85](https://github.com/KimntexX/IPR/issues/85)). D'ici là,
  **Ouvrir depuis un drive…** reste grisé.

drive-photo n'est pas une source de photos à retoucher : il partage des photos finies
(décision du 7 décembre 2026). Son API sert à l'envoi.
