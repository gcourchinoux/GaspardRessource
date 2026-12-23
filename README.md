# GaspardRessource

Explorateur de ressources Windows **en lecture seule**, en C++ natif Win32.
Il cible Windows XP SP3 (32 bits) et les versions plus récentes, avec le compilateur
Visual C++ 2010 (v100). Aucune dépendance externe : Win32, contrôles communs,
GDI+ et CRT statique.

## Compilation avec Visual Studio 2010

Ouvrir **Visual Studio Command Prompt (2010)** (environnement x86), puis :

```bat
nmake /f Makefile
build\Release\GaspardRessource.exe
```

Configurations : `nmake CFG=Debug`, `nmake CFG=Release clean`.
Le projet NMAKE `GaspardRessource.sln` / `GaspardRessource.vcxproj` peut
également être ouvert directement dans VS2010 : sélectionner Win32 puis F7.
Le Makefile fixe `WINVER` et `_WIN32_WINNT` à 0x0501, le sous-système à 5.01,
l'architecture x86 et utilise /MT (ou /MTd en Debug).

## Utilisation

- **Ouvrir** (Ctrl+O), déposer un fichier dans la fenêtre ou le passer en
  argument en ligne de commande. Les extensions ne sont pas un critère
  de reconnaissance.
- Naviguer dans l'arbre **fichier → type → nom/ID → langue**. Chaque feuille
  affiche la taille, l'offset fichier et la page de codes si disponible.
- Aperçu des bitmaps, des icônes et des curseurs, seuls ou en groupe, et des
  images BMP, PNG, JPEG, GIF et TIFF incorporées. Ces formats d'image ainsi
  que les fichiers ICO et CUR peuvent aussi être ouverts directement.
- Vue texte pour les chaînes STRING avec leurs identifiants, les informations
  VERSION, les menus, les dialogues, les raccourcis, le code source HTML, les
  manifestes et les données reconnues comme texte. Ctrl+H bascule entre
  l'aperçu et les octets en hexadécimal.
- **Export brut** (Ctrl+S) : octets exacts de la feuille, sans transformation.
- **Export natif** : BMP, ICO, CUR (reconstitution des groupes),
  PNG/JPEG/GIF, ANI, HTML, MANIFEST, TXT UTF-16LE pour STRING/VERSION.
  L'export brut reste disponible pour chaque composant individuel et pour
  les ressources personnalisées.
- **Exporter tout** (Ctrl+E) : choisir un dossier. L'application crée un
  sous-dossier unique, écrit chaque ressource en .bin, ajoute les fichiers
  natifs disponibles et un index.tsv UTF-16LE contenant type, nom, langue,
  taille, code page et noms des fichiers. Les erreurs sont signalées.
  Aucun fichier existant n'est écrasé.

## Formats reconnus

- Exécutables PE32 et PE32+ (EXE, DLL, SYS, OCX, CPL, SCR, MUI, FON, etc.),
  y compris ressources nommées, types personnalisés, variantes linguistiques.
- Fichiers de ressources binaires Win32 .res produits par le compilateur RC.

Le parseur ne charge ni n'exécute le fichier cible : ouverture GENERIC_READ,
mapping PAGE_READONLY et analyse des structures PE/RES avec contrôles de
bornes. Le code ne comporte aucune fonctionnalité de modification des
ressources. Les ressources d'un PE 64 bits sont lisibles sur un système 32 bits.

## Limites de cette première version

- Fichiers inférieurs à 2 Gio ; limites supplémentaires dues à l'espace
  d'adressage disponible sur XP 32 bits. Les PE sans ressources sont acceptés.
- Les fichiers DOS, NE (Windows 16 bits), objets COFF et formats de ressources
  propriétaires non PE/RES ne sont pas pris en charge.
- Aperçu hexadécimal et texte limité à 64 Kio (sauf STRING/VERSION structurés) ;
  l'export brut n'est pas tronqué. Aperçu image limité à 32 Mio et 8192 pixels
  par dimension. La prise en charge des décodages dépend de GDI+ du système.
- Les dialogues et les menus sont présentés sous forme de liste. Les formats
  sans aperçu dédié restent consultables en hexadécimal et exportables à l'identique.
- Pour les groupes d'icônes et de curseurs, préférence donnée à la même
  langue, puis à la langue neutre, enfin à la première variante disponible.
- Les chemins utilisent les dialogues classiques Win32 (MAX_PATH).
- La compatibilité avec VS2010/XP est une cible de conception ; elle doit
  être validée sur une installation réelle de Visual Studio 2010 et de XP.
  Les tests du parseur sont indépendants de Win32.

## Tests

Dans l'invite VS2010 :

```bat
nmake test
```

Ou sur un système avec GCC :

```sh
g++ -std=c++03 -Wall -Wextra -pedantic -I src tests/parser_tests.cpp src/resources.cpp -o parser_tests
./parser_tests
```

Les tests construisent des fichiers synthétiques PE32, PE32+ et RES en mémoire
et vérifient les ressources nommées, les langues, les offsets, le traitement
des fichiers corrompus et les conversions BMP/ICO. Pour une validation Windows,
ouvrir le binaire GaspardRessource.exe lui-même, puis une DLL système, vérifier
l'affichage et les exports, notamment après Ctrl+H.

## Organisation

- `src/resources.h/.cpp` : format PE/RES, indexation et conversions (C++03).
- `src/main.cpp` : interface Win32 Unicode, aperçus et exports.
- `src/app.rc` : informations de version.
- `Makefile`, `GaspardRessource.sln`, `GaspardRessource.vcxproj` : build.
- `tests/parser_tests.cpp` : tests unitaires sans dépendances.

Références : [format PE](https://learn.microsoft.com/windows/win32/debug/pe-format)
et [format des ressources](https://learn.microsoft.com/windows/win32/menurc/resource-file-formats).
