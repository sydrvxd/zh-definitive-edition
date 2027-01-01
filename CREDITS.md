# Herkunft und Urheber

ZH Definitive Edition ist eine **veränderte Fassung** des Quellcodes von „Command & Conquer: Generals – Zero Hour“, den
Electronic Arts im Jahr 2025 unter der GNU General Public License v3 mit Zusatzbedingungen veröffentlicht hat
(siehe [LICENSE.md](LICENSE.md)). Es ist kein Produkt von Electronic Arts und wird von EA weder unterstützt noch empfohlen.

EA has not endorsed and does not support this product.

Zum Spielen ist ein eigenes, gekauftes Exemplar des Originalspiels nötig. Die Mod liest dessen Dateien und verändert sie nicht.
Ihre Packs enthalten neue Modelle und überarbeitete Bilder, dazu Teile des Originals, auf denen sie aufbauen (Knochen, Bewegungen,
einzelne Netze und Bilder). Sie gehören weiter Electronic Arts und werden nach den
[Regeln von EA für Mods](https://www.ea.com/games/command-and-conquer/news/modding-faq) verwendet. Die Mod ist kostenlos.

Der Quellcode enthält Arbeit von:

- Electronic Arts Inc. und dem ursprünglichen Entwicklerteam
- [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode) und seinen Mitwirkenden: Fehlerbehebungen, Aufräumarbeiten
- [fbraz3/GeneralsX](https://github.com/fbraz3/GeneralsX) und seinen Mitwirkenden: 64 Bit, Linux und macOS, neue Grafik-, Ton- und Eingabeschicht (übernommen am 29.12.2026, Stand b00b5ef95)

Die Vermerke dieser Autoren stehen unverändert in den Kommentaren des Quellcodes. Änderungen für ZH Definitive Edition sind dort
mit „Definitive Edition“ gekennzeichnet; sie begannen am 28.12.2026.

Verwendete Bibliotheken: SDL3 und SDL3_image (zlib), FFmpeg (LGPL 2.1), miniaudio (gemeinfrei/MIT-0), GLM (MIT), zlib,
Jolt Physics (MIT), stb (gemeinfrei/MIT), d3d8to9 (BSD 2), LZH-Light. Die Schriften in `assets/fonts` stehen unter den dort beiliegenden Lizenzen.

## Jolt Physics

Trümmer und andere Körper im Bild werden mit [Jolt Physics](https://github.com/jrouwe/JoltPhysics) 5.7.0 von Jorrit Rouwe berechnet.
Die Lizenz (MIT):

> Copyright 2021 Jorrit Rouwe
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
> files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
> modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
> Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
> Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
> WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
> COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
> ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
