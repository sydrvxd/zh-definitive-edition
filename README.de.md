# ZH Definitive Edition

**EA has not endorsed and does not support this product.**
(EA hat dieses Produkt nicht gebilligt und unterstützt es nicht.)

Engine für C&C Generals Zero Hour, kein Produkt von EA: 64 Bit, Direct3D 11, stabile Partien im LAN mit automatischer Reparatur.
EA has not endorsed and does not support this product.

Läuft mit den Dateien eines eigenen Exemplars des Originalspiels. Herkunft und Lizenz: [CREDITS.md](CREDITS.md), [LICENSE.md](LICENSE.md).

## Aufbau

| Ordner | Inhalt |
|---|---|
| `Core/GameEngine` | Spielkern: Oberfläche, Netzwerk, Dateien |
| `Core/GameEngineDevice` | Verbindung zur Grafik |
| `Core/Definitive` | Moderne Schicht: Grafiktreiber, Ton, Video, Fenster und Eingabe, Diagnose |
| `Core/Libraries` | 3D-Bibliothek, Mathematik, Kompression |
| `Game/Code` | Spielregeln, Computergegner, Spielstände |
| `Tests` | Automatische Tests |
| `Tools/Setup` | Setup und Deinstallation, gebaut von `setup.ps1` |
| `Tools/PictureMaker` | Erzeugt auf dem eigenen PC schärfere Bilder aus dem eigenen Spiel |
| `Tools/EffectMaker` | Simuliert und zeichnet Rauch, Feuer, Staub, Funken und Spuren und packt sie in `Effects.pack`. Enthält nur eigene Bilder und darf weitergegeben werden. Das Originalspiel dient nur als Maß für Größe, Farbe und Deckkraft |
| `cmake/product.cmake` | **Name und Version des Spiels, nur hier ändern** |

## Bauen

    pwsh build.ps1

Das Skript baut mit Visual Studio 2019 oder neuer. vcpkg wird über `VCPKG_ROOT` gefunden. Ergebnis: `build/win64/Game/ZHDefinitive.exe`. `stage.ps1 -Out Ordner` stellt alles zum Starten zusammen.

## Setup für die Mitspieler

    pwsh setup.ps1 -Stage build/stage

Packt den zusammengestellten Ordner in eine Datei unter `build/setup`. Hinein kommen nur Dateien der festen Liste im Skript, eine unbekannte Datei bricht ab. Die großen Packs mit Modellen und Bildern liegen gepackt in Datenteilen unter 2 GB daneben (`…-Data-1.bin` und so weiter), und gehören an dieselbe Stelle zum Herunterladen (`-From`, sonst das Release `v<Version>-<Nummer>` dieses Projekts auf GitHub). Die Spieler laden nur die Setup-Datei. Sie holt sich, was fehlt, prüft jeden Block mit SHA-256 und schreibt ihn gleich an seinen Platz. Nach einem Abbruch geht es dort weiter, bei einer neuen Version kommen nur die geänderten Packs. Liegen die Datenteile neben dem Setup, nimmt es diese und braucht kein Internet. Es schickt nichts über den Spieler mit. Beim ersten Mal dauert das Packen rund eine Viertelstunde, danach liegen die Blöcke in `build/setup-cache`.
Die Nummer am Ende (zum Beispiel `0.1.0-222197`) entsteht aus den SHA-256-Werten aller Dateien des Spiels. Steht bei allen dieselbe, haben alle dasselbe Spiel: im Setup, in Windows unter „Apps“ und im Spiel unter „Optionen“.
Ohne Fenster: `/S "/D=Ordner" "/GAME=Ordner des Originalspiels"`, alle Angaben und die Rückgabewerte stehen am Anfang von `Tools/Setup/Setup.cs`.

    pwsh Tests/Setup/setup.ps1 -Setup <Datei> -Original <Originalspiel> -Work <leerer Ordner>
    pwsh Tests/Setup/net.ps1 -Setup <Datei> -Original <Originalspiel> -Work <anderer leerer Ordner>   # Laden aus dem Netz, gleichzeitig möglich
    pwsh Tests/Setup/update.ps1 -Setup <Datei> -Original <Originalspiel> -Work <anderer leerer Ordner>   # der Knopf im Hauptmenü, siehe unten

Die Packs enthalten auch Teile des Originalspiels (Knochen, Bewegungen, überarbeitete Bilder). [EA erlaubt das in Mods](https://www.ea.com/games/command-and-conquer/news/modding-faq), solange sie kostenlos sind. Nicht erlaubt sind Musik, Logos und Marken von EA, und fremde Mods gehören auch nicht hinein. `python Tools/Setup/nologos.py <Pictures.pack> <neue Datei>` nimmt die Logos heraus, das Skript prüft das. Auf die Webseite gehört ganz oben der Satz „EA has not endorsed and does not support this product.“ Neben das Setup legt das Skript den Quellcode desselben Standes und den von FFmpeg, beides gehört laut Lizenz an dieselbe Stelle wie der Download.

## Hinweis auf eine neue Version

Das installierte Spiel lädt einmal je Start `https://zh-definitive.de/update.txt` (`Platform/Update.h`) und zeigt im Hauptmenü einen Knopf, wenn es eine neuere Version gibt. Dabei wird nichts über den Spieler mitgeschickt, die Webseite sieht nur die IP-Adresse, wie bei jedem Aufruf. Abschalten lässt es sich unter „Definitive Edition“, „Interface“ oder mit `LookForUpdates = no` in der Options.ini. Testläufe und selbst gebaute Spiele ohne Setup fragen nie nach.
Auf Knopfdruck lädt das Spiel das neue Setup, prüft es und beendet sich. Das Setup ersetzt die Dateien (`/UPDATE`) und startet das Spiel wieder.

Der Text ist mit einem privaten Schlüssel unterschrieben (ECDSA P-256), der öffentliche steht in `Update.cpp`. Ohne gültige Unterschrift liest das Spiel nichts davon, und es startet nur die Datei mit der Länge und dem SHA-256-Wert aus diesem Text. Wer die Webseite oder den Download verändert, kann deshalb niemandem ein anderes Programm unterschieben. Ältere Versionen bietet das Spiel nie an. Der private Schlüssel gehört weder in dieses Projekt noch auf die Webseite.

    pwsh Tools/Setup/update.ps1 -Setup <neues Setup> -Key <privater Schlüssel> -Out update.txt

Die Datei darf erst auf die Webseite, wenn das Setup herunterzuladen ist.

## Protokoll jeder Partie

Jede Partie gegen den Computer oder im Netz hinterlässt eine Datei in `MatchLogs` (`MatchLog.h`): die Aufzeichnung ohne Namen, Adressen und Uhrzeit und alle 30 Sekunden, was jeder Spieler hat. `python Tools/MatchLog/matchlog.py show|builds|table|replay|check <Datei>` liest sie, `check` rechnet die Partie mit demselben Programmstand nach. Von selbst wird keine Partie verschickt.

Der Knopf „Share match“ auf dem Ergebnisbildschirm schickt die Partie nach einer Rückfrage an `https://zh-definitive.de/api/match` (`MatchShare.h`), und zwar nur als Zahlen: ohne Namen, ohne Texte, ohne Dateiformat, in dem etwas anderes Platz hätte. Die Form steht in `Tools/MatchLog/zhm.py`.

- `Tools/MatchLog/receiver.py` ist die Annahmestelle auf dem Server (`server/` hat Dockerfile, Compose- und nginx-Teil). Sie nimmt nur an, was genau in die Form passt, und gibt nichts heraus.
- `Tools/MatchLog/shared.py prepare|fetch|check` holt die Partien ab und rechnet jede nach. Das Spiel läuft dabei in einem Kasten ohne Netz und ohne Zugriff auf Dateien des Nutzers (`Box.cs`, ohne Administratorrechte). Nur was mit allen Prüfsummen übereinstimmt, wird eine `*.zhmatch` für `matchlog.py`, mit den Werten aus der eigenen Rechnung.
- `Tests/Share/receiver.py` und `Tests/Share/shared.py` greifen beides mit gefälschten und kaputten Partien an.

## Physik im Bild

Trümmer, einstürzende Gebäude, die Federung der Fahrzeuge und geschleuderte Soldaten berechnet Jolt Physics in einem eigenen Thread (`Core/Definitive/Physics`, Anbindung in `W3DPicturePhysics`, `W3DCollapse`, `W3DRides` und `W3DFigures`). Es geht nur um das Bild: Die Partie liest davon nichts, Computer mit und ohne Physik spielen dieselbe Partie.
Neue Modelle brauchen keine Vorarbeit: Gebäude zerlegt das Spiel selbst, sobald sie schwer beschädigt sind, und Figuren erkennt es an den Namen der Knochen. Ein Netz kann in seinem Textfeld (`W3D_CHUNK_MESH_USER_TEXT`, mit einer Null am Ende) `stuff=metal`, `stuff=wood` oder `stuff=cloth` sagen, sonst gilt es als Stein.
Aus mit `PicturePhysics = no` in `Options.ini`, für Tests auch mit `DEFINITIVE_PHYSICS=0`. Ohne Physik sieht alles aus wie im Original.

Lose Teile stehen nicht einzeln in der Szene, `W3DPieceCloud` zeichnet alle zusammen: Teile mit demselben Material brauchen einen Aufruf. Staub und Funken haben ein Budget je Sekunde der Partie, nicht je Bild.
Ansehen: `$env:DEFINITIVE_SHOW_DEATH='EXPLODED'; pwsh Tests/Lan/object.ps1 -Object GLABarracks -States DIE4,DIE24,DIE68,DIE210` fotografiert einen Einsturz (Schritte nach dem Ende des Objekts). Im Protokoll jedes Tests stehen Zeilen mit `PHYSICS on` oder `PHYSICS off` samt Zahl der Körper und eigener Rechenzeit.
Tempo mit und ohne Physik nur gleichzeitig messen (zwei Spiele, gemeinsamer Start über die Datei `<Protokoll>.go`): Nacheinander schwankt die Last des PCs stärker als der Unterschied.

## Testen

Bevor etwas nach `main` kommt:

    pwsh check.ps1

Das baut den eingecheckten Stand, führt alle Einzeltests aus und spielt dann gleichzeitig die 42 Partien und eine LAN-Partie mit Reparatur. Nur Stände, die das bestanden haben, nimmt `main` an, in allen Arbeitskopien: Dafür sorgt `Tests/Hooks/reference-transaction` (nach dem Klonen einmal `pwsh check.ps1 -Install`). Reine Texte und `Tools` dürfen ohne Prüfung hinein. Bild, Tempo und Menüs prüft es nicht, dafür sind die Skripte weiter unten da.

Einzeln:

    pwsh stage.ps1 -Out build/stage -Packs <Ordner mit Effects.pack> -GamePath <Ordner des Originalspiels>
    pwsh build.ps1 -Tests
    pwsh Tests/Lan/regression.ps1
    pwsh -Command "./Tests/Lan/lan.ps1 -Seeds 11,42 -Frames 3600 -JoinOpt desync1500again900"

Während der Arbeit genügen die mittleren beiden Zeilen: `build.ps1 -Tests` baut die Unit-Tests und führt sie aus (dafür ist kein Spiel nötig), `regression.ps1` spielt in etwa einer Minute 42 Partien ohne Bild und vergleicht ihre Prüfsummen mit den gespeicherten. Beide melden Fehler über den Exitcode.

Nicht gesetzte Variablen findet ein zweites Programm, in dem jede lokale Variable ohne Wert ein Muster bekommt. Alle Partien müssen damit gleich bleiben:

    pwsh build.ps1 -Fill
    pwsh stage.ps1 -Fill -Out build/stage-fill -Packs <Ordner> -GamePath <Ordner>
    pwsh Tests/Lan/regression.ps1 -Game build/stage-fill

| Skript in `Tests/Lan` | Aufgabe |
| --- | --- |
| `regression.ps1` | Gespeicherte Partien: alle Seiten und Generäle, 31 Karten, alle Stufen der Computergegner, dazu 6 aufgezeichnete Partien zweier Personen. `-Only defcon*` spielt eine Auswahl, `-Accept` übernimmt neue Werte nach einer gewollten Änderung. Einzelheiten in `Tests/Replays/README.md` |
| `duel.ps1` | Zwei Stufen der Computergegner gegeneinander, zwölf Armeen mit getauschten Plätzen: wer gewinnt, was gebaut und zerstört wird |
| `conditions.ps1` | Dieselbe Partie unter Bedingungen, die nichts ändern dürfen: Fenster, Auflösung, Grafikoptionen, Bilderpakete, Last, Paketverlust, eine andere Partie davor im selben Programm. `pair-...` vergleicht zwei Spieler mit verschiedenen Bedingungen. Alles mit `window` braucht die Grafikkarte |
| `mouse.ps1` | Klickt mit beiden Maustasten auf eine Einheit und auf den Boden, mit beiden Einstellungen für Befehle (Optionen, „Right Click Gives Orders“), und schaltet die Einstellung dazwischen im Menü um. |
| `endurance.ps1` | Lange Partien mit 8 Spielern, zeigt Speicher und Tempo im Verlauf. `-Pair` spielt zu zweit mit Reparaturen eines großen Spielstands |
| `bones.py <Originalspiel> <Paket>` | Vergleicht die Knochen neuer Modelle mit den alten. Docks, Ausgänge und Mündungen kommen aus den Modellen: Weicht ein Knochen ab, laufen Partien mit und ohne Paket auseinander |
| `crash.py <Datei.dmp>` | Fehler, Funktion und Aufrufkette aus einem Absturzbericht (`CrashDumps` im Ordner für Einstellungen) |
| `smooth.ps1` | Ruckelt das Spiel? Partie mit 7 Computergegnern und Bild in 2560x1440, gemessen vom ersten Bild an, dabei besucht die Kamera die Basen und Gefechte. Gibt für jeden Abschnitt Durchschnitt, langsamstes Prozent und längstes Bild aus, dazu die Ursachen aller Bilder über 50 ms, und meldet jedes Bild mit mehr als 50 ms Arbeit nach den ersten zehn Sekunden als Fehler. Mit `-Before <alter Programmordner>` spielen beide Programme gleichzeitig dieselbe Partie, verglichen wird die Arbeit des Hauptthreads. `-Quiet` misst allein auf dem Rechner und prüft die Ziele: 120 Bilder pro Sekunde im Schnitt, 60 im langsamsten Prozent |
| `profile.py <Prozessnummer>` | Zeigt, womit ein laufendes Spiel seine Zeit verbringt |

Welche Bilder lange dauern und warum, schreibt auch eine normale Partie mit: `DEFINITIVE_STALLS=<Datei>` hält jedes Bild über 25 ms mit seinen Ursachen fest (`DEFINITIVE_STALLS_MS` ändert die Grenze). Ohne die Variable kostet das nichts. `DEFINITIVE_NO_LOAD_AHEAD=1` schaltet zum Vergleich das Vorausladen der Modelle ab.

`lan.ps1` lässt zwei Spiele ohne Bild eine LAN-Partie spielen und vergleicht die Prüfsummen (`-HostSet` und `-JoinSet` geben jeder Seite eigene Einstellungen), `lobby.ps1` geht durch die echte Lobby, `view.ps1` und `menus.ps1` machen Bilder. `object.ps1 -Object GLACommandCenter` stellt ein beliebiges Objekt auf die Karte und fotografiert es in allen Zuständen. `DEFINITIVE_USER_DATA` gibt einem Test einen eigenen Ordner für Einstellungen und Aufzeichnungen (die Skripte setzen ihn selbst), dann stört er auch ein laufendes Spiel nicht. Mit `DEFINITIVE_OFFSCREEN=1` liegt das Fenster außerhalb des Bildschirms. `DEFINITIVE_MEMORY_LOG=<Datei>` schreibt alle paar Sekunden auf, wie viele Texturen und Puffer auf der Grafikkarte liegen und wie viel davon noch als Kopie im Hauptspeicher steht. `DEFINITIVE_LOSE_DEVICE=<Anzahl Bilder>` täuscht einmal den Verlust der Grafikkarte vor, `resize<Frame>` in `-Opt` wechselt mitten in der Partie die Auflösung und zurück: Danach muss jede Textur wieder da sein. Eingebaute Fehler gehören nur in `-JoinOpt`: Bekommen beide Seiten denselben Fehler, bleiben sie gleich und der Test sagt nichts aus.

`film.ps1 -Scene Tests/Lan/scenes/collapse.txt` filmt eine Szene, unsichtbar und ohne Ton am Lautsprecher (braucht ffmpeg). Jedes Bild ist ein fester Schritt der Partie, 60 je Sekunde, deshalb läuft der Film auf jedem Computer flüssig, und mit `-Old` entsteht derselbe Augenblick im Aussehen des Originals. Der Ton der Szene wird im selben Takt berechnet und liegt im Film. Objekte, Befehle, Kamerafahrten und Zeitlupe stehen in der Textdatei, alle Befehle erklärt der Anfang von `ShowDemo.cpp`.

`return.ps1` beendet einen Spieler mitten in der Partie wie bei einem Absturz, startet ihn neu und lässt ihn zurückkehren (`-Scenarios join,host,repair1`, ohne Angabe alle; höchstens vier auf einmal, sonst wird der PC zu langsam). `returnlobby.ps1` macht dasselbe durch Lobby und Hauptmenü und macht Bilder davon.

## Regeln

- Was das Spiel berechnet, muss auf allen Computern gleich sein: kein Zufall, keine Uhrzeit und keine nicht gesetzten Werte in `GameLogic`.
- Nach jeder Änderung an der Spiellogik eine aufgezeichnete Partie nachrechnen und die Prüfsummen vergleichen.
