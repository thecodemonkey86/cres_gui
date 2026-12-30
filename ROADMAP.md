# Win32-Roadmap für creslib.gui

Ziel der ersten Etappe ist ein kleines Formular, das einen Namen entgegennimmt und per Klick eine Begrüßung anzeigt. Das vorhandene Beispiel in `examples/hello` soll dabei unverändert weiterlaufen.

## M1 – Steuerelemente und Ereignisse unterscheiden (abgeschlossen)

- In `native/cresgui_win32.c` den Parameter `bool button` durch einen Steuerelementtyp ersetzen. Den Typ je Widget-ID speichern und bei der Auswertung von `WM_COMMAND` berücksichtigen.
- In der Warteschlange Ereignisart und Widget-ID gemeinsam speichern. Beides über die native Schnittstelle an `Window.waitEvent()` übergeben. Die Cres-API für Klicks bleibt erhalten.
- Festlegen und testen, dass `waitEvent()` nach dem Schließen `null` liefert und wiederholtes `close()` erlaubt ist.

**Abnahme bestanden** — `t01_win32` besteht unverändert. `t02_events` prüft, dass trotz einer Label-Meldung zwischen den Klicks nur die beiden Buttonklicks in der Reihenfolge B, A ankommen. Der Test prüft auch wiederholtes Schließen und Warten nach dem Schließen. Das unveränderte Beispiel `examples/hello` lässt sich mit MSVC kompilieren.

## M2 – Einzeilige Texteingabe (abgeschlossen)

- `addTextBox(initialText)` und `getText(id)` ergänzen. Für den Rückweg von UTF-16 nach UTF-8 die Speicherfreigabe an der Cres/C-Grenze klären und testen.
- Beispiel `examples/greeting` mit Eingabefeld, Button und Ausgabelabel erstellen. Beim Klick den aktuellen Inhalt auslesen. Dafür ist kein Änderungsereignis nötig.

**Abnahme bestanden** — Unter Windows Build 26300 mit MSVC x64 bestehen `t01_win32`, `t02_events` und `t03_text` mit `cresc` und `crescc`. Beide Beispiele kompilieren. `t03_text` prüft leere und lange Texte, Umlaute, 😀, eine ungültige ID und das Lesen von Labels und Buttons. Der Tastaturtest prüft den Anfangsfokus, simuliert Eingabe, Tab und Leertaste per Win32-Nachrichten und kontrolliert Fokus, Klick und Feldinhalt. Eine manuelle Sichtprüfung steht aus.

`getText` liefert eine unabhängige Kopie. C gibt den UTF-16-Puffer direkt nach der Konvertierung frei. Das lokale Handle `NativeText` gibt den UTF-8-Puffer über `cgw_text_free` frei, sobald Cres den String kopiert hat (R-15.8). Der Test liest mehrfach und prüft den ersten Wert nach dem Schließen erneut.

## M3 – Auf Eingaben reagieren (abgeschlossen)

- `TextChanged`, `setEnabled(id, enabled)` und Fokussteuerung ergänzen. Dokumentieren, welche Ereignisse beim Erzeugen und bei `setText()` entstehen.
- Im Formular den Button nur bei gültiger Eingabe aktivieren.

`addTextBox(initialText)` erzeugt kein Ereignis. Jede Win32-Meldung `EN_CHANGE` des Eingabefelds erzeugt genau ein `TextChanged`. Das gilt beim Tippen und Löschen sowie bei jedem erfolgreichen `setText()` auf einem Textfeld, auch bei identischem Text. Labels und Buttons melden keine Textänderungen. Das Ereignis enthält die Widget-ID. `getText(id)` liest den aktuellen Inhalt, der bei mehreren ausstehenden Ereignissen bereits neuer sein kann.

`setFocus(id)` setzt nach `show()` den Fokus auf ein sichtbares, aktiviertes Textfeld oder einen Button. Bei ungeeigneten Zielen wird eine `GuiException` mit Code 87 ausgelöst. Deaktiviert `setEnabled(id, false)` das fokussierte Element, wechselt der Fokus zum nächsten aktiven Element in der Tab-Reihenfolge oder zum Fenster. Im Beispiel `greeting` ist der Button nur aktiv, wenn nach `trim()` ein Name übrig bleibt.

**Abnahme bestanden** — Unter Windows Build 26300 mit MSVC x64 bestehen `t01_win32` bis `t04_changes` mit `cresc` und `crescc`. Beide Beispiele kompilieren. `t03_text` prüft die Änderungen vor dem Tastaturklick. `t04_changes` prüft Fokus, Buttonzustand beim Tippen, Löschen und Setzen von Text sowie die Reihenfolge von Änderung und Klick ohne doppelte Meldungen. Eine manuelle Sichtprüfung steht aus.

## M4 – Layout und Skalierung (implementiert, Sichtprüfung teilweise offen)

- Die bisherige vertikale Anordnung als Standard behalten. Abstände und Höhen an Schrift und DPI anpassen, eine horizontale Buttonzeile ermöglichen und eine Mindestgröße für das Formular vorsehen.

**Abnahme** — Bei 100 %, 150 % und 200 % Skalierung bleiben Eingabe und Buttons bis zur Mindestgröße vollständig sichtbar. Größenänderungen und Tab-Reihenfolge manuell prüfen.

`Window::open` nimmt Außenmaße bei 96 DPI an. Die Win32-Anbindung verwendet Per-Monitor V2 (ab Windows 10 Version 1703) und die Systemschrift für Meldungen. Bei DPI-Wechseln berechnet sie Schrift, Abstände, Zeilenhöhen und Mindestgröße neu. Längere Buttontexte können das Fenster auch nach `setText` verbreitern. Einzeilige Textfelder scrollen horizontal.

`addButton` beginnt wie bisher eine eigene Zeile. Direkt danach fügt `addButtonBeside(text)` rechts einen weiteren Button mit eigener ID hinzu. Der Aufruf lässt sich wiederholen. Ohne unmittelbar vorhergehenden Button entsteht eine `GuiException` mit Code 87. Die Buttons teilen sich die Breite gleichmäßig. Die Tab-Reihenfolge folgt der Erzeugungsreihenfolge.

**Automatisch geprüft** — Windows Build 26300, MSVC x64. `t01_win32` bis `t05_layout` bestehen mit `cresc` und `crescc`. Beide Beispiele kompilieren. `t05_layout` simuliert `WM_DPICHANGED` mit 96, 144 und 192 DPI und berücksichtigt den unveränderten Rahmen des realen Monitors. Der Test prüft Schriftgröße, Abstände, Sichtbarkeit bei Mindestgröße und nach Vergrößerung, Tab-Reihenfolge und Aktivierung des zweiten Buttons per Leertaste.

**Sichtprüfung** — Bei 100 % blieben in `examples/greeting` Eingabefeld und beide Buttons bis zur Mindestbreite sichtbar. Tab führte vom ausgefüllten Feld zu „Begrüßen“ und „Leeren“. Beide Aktionen funktionierten per Leertaste. Nach „Leeren“ war die Eingabe wieder fokussiert. Offen bleibt die Sichtprüfung bei realen 150 % und 200 %.

## M5 – Auswahl und Dialoge (abgeschlossen)

- Checkbox und Auswahlliste mit lesbarem Zustand und Änderungsereignissen ergänzen. Danach einen Dateiauswahldialog mit Besitzerfenster anbinden.

**Abnahme** — Ein Einstellungsbeispiel liest die Auswahl aus. Tests prüfen Zustandswechsel. Beim Dialog werden Auswahl, Abbruch und Fehler unterschieden und Unicode-Pfade korrekt übernommen.

`addCheckBox(text)` erzeugt eine Checkbox ohne Häkchen. `isChecked(id)` liest den Zustand, `setChecked(id, value)` setzt ihn. `addComboBox()` erzeugt eine Dropdownliste ohne Vorauswahl. `addItem(id, text)` hängt einen Eintrag an und liefert dessen nullbasierten Index. `getSelectedIndex(id)` und `setSelectedIndex(id, index)` verwenden −1 für keine Auswahl. `getText(id)` liefert den gewählten Text oder einen leeren String. Für `setText` auf der Liste, falsche Widgettypen oder ungültige Indizes gilt Fehler 87.

Die Erstellung und das Anhängen von Einträgen erzeugen keine Ereignisse. Änderungen per Bedienung oder Setter melden `CheckedChanged` bzw. `SelectionChanged`. Wiederholtes Setzen desselben Werts bleibt ohne Ereignis.

`openFileDialog()` öffnet einen modalen Dialog für eine bestehende Datei mit dem aufrufenden Fenster als Besitzer. Das Ergebnis ist der vollständige Pfad oder `null` bei Abbruch. Bei Fehlern enthält `GuiException.nativeCode` den Win32-Fehler bzw. den erweiterten Dialogfehler.

**Automatisch geprüft** — Windows Build 26300, MSVC x64. `t01_win32` bis `t06_choices` bestehen mit `cresc` und `crescc`. Der neue Test prüft Zustände, Ereignisreihenfolge, ungültige Aufrufe, Auswahl einer temporären Unicode-Datei und Abbruch im echten Dialog sowie Fehler 1400 bei geschlossenem Besitzer. Alle drei Beispiele kompilieren. Die manuelle Sichtprüfung von `examples/settings` steht aus.

## M6 – Mehrere Fenster (abgeschlossen)

- Eine gemeinsame Ereignisschleife für Fenster desselben UI-Threads entwerfen. Ereignisse eindeutig einem Fenster zuordnen und festlegen, wann die Anwendung endet.

**Abnahme** — Zwei Fenster mit gleichen lokalen Widget-IDs reagieren unabhängig. Das Schließen eines Fensters lässt das andere bedienbar. Nach dem letzten Fenster endet die Schleife ohne weiteren Klick.

`Window::waitAnyEvent()` liefert die Ereignisse aller offenen Fenster des aufrufenden UI-Threads in Eingangsreihenfolge. Auch noch nicht angezeigte Fenster zählen. `event.windowId` entspricht `window.windowId()`. Diese ID bleibt nach dem Schließen lesbar und wird auf dem Thread nicht erneut vergeben. Widget-IDs gelten jeweils innerhalb eines Fensters.

`window.waitEvent()` entnimmt nur Ereignisse dieses Fensters. Beide Methoden lesen dieselben Warteschlangen, jedes Ereignis wird höchstens einmal geliefert. Beim Schließen entfallen ausstehende Ereignisse des betroffenen Fensters. Ohne offene Fenster liefert `waitAnyEvent()` sofort `null`. Ein späteres `open` ermöglicht eine neue Schleife. Bei externem `WM_QUIT` liefern beide Methoden ebenfalls `null` und reichen die Nachricht weiter.

**Abnahme bestanden** — Unter Windows Build 26300 mit MSVC x64 bestehen `t01_win32` bis `t07_windows` mit `cresc` und `crescc`. Der neue Test prüft gleiche Button-IDs, die Klickfolge A, B, A, einen weiteren Klick in B nach dem Schließen von A und das Ende nach dem letzten `WM_CLOSE`. Er prüft außerdem das kombinierte Warten und das Schließen mit ausstehenden Ereignissen. Alle vier Beispiele kompilieren. `examples/windows` zeigt zwei unabhängige Zähler.

## M7 – Native Windows-Darstellung (abgeschlossen)

Die Win32-Anbindung verwendet die Windows-Designs für Buttons, Checkboxen, Textfelder und Auswahllisten. Vorhandene Cres-Programme übernehmen die Änderungen beim nächsten Build. Die Systemschrift für Meldungen wird bei negativer Zeichenhöhe auf mindestens 10 pt angehoben. Außenabstände, Zeilenhöhen und Innenabstände der Eingabe skalieren mit der DPI. Die geschlossene Auswahlliste berücksichtigt die tatsächliche Rahmenhöhe.

MSVC fordert Common Controls 6 über das Anwendungsmanifest an. Beim Verteilen eine erzeugte `.exe.manifest` neben der EXE belassen. Auch für den Interpreter aktiviert die Bibliothek während der Widget-Erzeugung das Design über die optionale Manifestressource 124 der Systemdatei `shell32.dll`. Fehlt sie, gilt das Standarddesign des jeweiligen Prozesses.

**Abnahme** — Windows Build 26300, MSVC x64. Alle acht Tests bestehen mit `cresc` und `crescc`. `t08_styles` prüft bei aktivem Design außerhalb des hohen Kontrasts die vier Widgettypen sowie Eingaberänder und Listenhöhe bei simulierten 96, 144 und 192 DPI. Die vier Beispiele bestehen `cresc check` und `crescc build`. Sichtprüfung von `examples/settings` bei 100 % bestanden. Bei 150 % und 200 % wurden nur die Maße automatisiert geprüft.

## M8 – Dark Mode (abgeschlossen)

Neue Fenster folgen mit `WindowTheme::System` dem Windows-App-Design. Bei Änderungen der Windows-Einstellungen, des Designs oder der Systemfarben wertet das Fenster die Einstellung erneut aus. Mit `window.setTheme(WindowTheme::Dark)` oder `window.setTheme(WindowTheme::Light)` lässt sich das Design je Fenster festlegen. `window.setTheme(WindowTheme::System)` stellt die Automatik wieder her. Das Beispiel `examples/theme` zeigt alle drei Varianten.

`window.isDarkMode()` meldet, ob die Bibliothek die dunklen Farben verwendet. Bei hohem Kontrast oder deaktivierten visuellen Designs bleiben die Systemfarben erhalten. Für geschlossene Fenster lösen beide Methoden eine `GuiException` mit Code 1400 aus. Ein Designwechsel erzeugt kein eigenes GUI-Ereignis.

Die Titelleiste und die nativen Steuerelemente verwenden die auf dem jeweiligen Windows-Build verfügbaren Designs. Die Darstellung der Systemdialoge bleibt Windows überlassen. Die Bibliothek ändert keine Systemeinstellungen.

**Abnahme** — Windows Build 26300, MSVC x64. Alle neun Tests bestehen mit `cresc` und `crescc`. Alle fünf Beispiele bestehen `cresc check` und `crescc build`. `t09_theme` prüft die Systemvorgabe, Windows-Änderungsmeldungen, unabhängige Fenster, Feldfarben, Fokus, Inhalte und Ereignisreihenfolge. Sichtprüfung von `examples/theme` bei 100 % mit hellem Systemdesign, erzwungenem Dunkelmodus, geöffneter Liste, deaktivierten Elementen und Rückkehr zur Automatik bestanden. Ein echter Wechsel des Windows-App-Designs und hoher Kontrast wurden nicht am Desktop getestet.

## Zweite Etappe – Ein kleiner Texteditor

Ziel ist, in `examples/editor` eine UTF-8-Textdatei zu öffnen, zu bearbeiten und unter einem gewählten Namen zu speichern. Beim Schließen oder Öffnen einer anderen Datei sollen ungespeicherte Änderungen geschützt bleiben. Dateizugriff und Änderungsstatus gehören ins Cres-Beispiel. Die Win32-Anbindung stellt Steuerelemente, Dialoge und Ereignisse bereit. Die API-Namen der geplanten Meilensteine sind Vorschläge.

M9 und M10 lassen sich unabhängig entwickeln. M11 verbindet beide zum vollständigen Arbeitsablauf. M12 ergänzt die Bedienung über Menü und Tastatur. Die bisherigen Beispiele sollen unverändert funktionieren.

## M9 – Mehrzeiliges Textfeld und flexible Höhe (abgeschlossen)

`addTextArea(initialText, minRows)` erzeugt eine Textfläche mit mindestens `minRows` Textzeilen. Sie erhält die freie Höhe des Fensters. Alle anderen Zeilen behalten ihre Höhe. Eine zweite Textfläche im selben Fenster, weniger als eine Zeile oder eine Mindestzeilenzahl mit mehr als 32 767 Pixeln Texthöhe führt zu einer `GuiException` mit Code 87.

Enter fügt einen Zeilenumbruch ein. Tab und Umschalt+Tab wechseln den Fokus. Lange Zeilen werden am Feldrand umbrochen, längere Texte lassen sich vertikal scrollen. Anfangstext und `setText` akzeptieren LF und CRLF. `getText` liefert LF und behält nur die eingegebenen Zeilenumbrüche bei. Das Erzeugen bleibt ereignislos. Jedes erfolgreiche `setText` meldet genau ein `TextChanged`, auch bei unverändertem Text. Fokus, Aktivierung und Design funktionieren wie bei `addTextBox`.

**Abnahme bestanden** — Unter Windows Build 26300 mit MSVC x64 bestehen alle zehn Laufzeittests mit `cresc run` und `crescc run`. Alle sechs Beispiele bestehen `cresc check` und `crescc build`.

`t10_textarea` prüft Unicode, gemischte Zeilenenden, Eingabe nach mehr als 64 KiB, Scrollen, Ereignisse, Fokus und Tastaturbedienung. Bei simulierten 96, 144 und 192 DPI bleiben an der Mindestgröße vier Textzeilen und alle Buttonzeilen sichtbar. Beim Vergrößern wächst nur die Textfläche. Wie `t05_layout` misst nun auch `t08_styles` im DPI-Kontext des Fensters, damit Windows bei 125 % Skalierung die gemessenen Pixelwerte nicht umrechnet.

**Sichtprüfung** — Im Editor bei 125 % und hellem Windows-Design waren Beispieltext, Zeichenanzahl und beide Buttons sichtbar. Enter erhöhte die Zeichenanzahl um eins und aktivierte „Beispiel wiederherstellen“. Tab und Umschalt+Tab wechselten den Fokus in beide Richtungen. Die Mindestgröße wurde automatisiert geprüft. Reale 150 % und 200 %, ein Wechsel des Windows-App-Designs und hoher Kontrast bleiben offen.

## M10 – Speichern unter und Dateifilter (geplant)

- `saveFileDialog` mit Besitzerfenster, vorgeschlagenem Namen, Standarderweiterung und Überschreibwarnung ergänzen. Gemeinsame Filter für Öffnen und Speichern vorsehen. Der bisherige Aufruf `openFileDialog()` bleibt gültig.
- Wie bei M5 einen Pfad, `null` bei Abbruch oder eine `GuiException` bei Fehler liefern. Der Dialog selbst legt keine Datei an und verändert keine vorhandene Datei.

**Abnahme** — `t11_file_dialogs` prüft einen neuen Unicode-Pfad, fehlende und bereits vorhandene Erweiterungen, Filterwahl, Abbruch, abgelehntes Überschreiben und einen geschlossenen Besitzer. Inhalt einer vorhandenen Testdatei vor und nach dem Dialog vergleichen. Nach M9 im Editor Öffnen und Speichern unter mit temporären UTF-8-Dateien erproben.

## M11 – Ungespeicherte Änderungen schützen (geplant)

- Standardmäßig schließt das Fenster wie in M6. Optional meldet `WM_CLOSE` zunächst `CloseRequested` mit Fenster-ID und Widget-ID 0. Bis zur Entscheidung weitere Schließanfragen desselben Fensters zusammenfassen. `cancelClose()` erlaubt eine neue Anfrage. `close()` schließt weiterhin direkt und wiederholbar.
- Einen modalen Bestätigungsdialog mit Besitzerfenster anbieten. Im Editor vor dem Schließen und vor dem Öffnen einer anderen Datei „Speichern“, „Verwerfen“ oder „Abbrechen“ anbieten. Bei Abbruch oder Schreibfehler bleiben Text und Änderungsstatus erhalten. Nach erfolgreichem Laden darf ein ausstehendes `TextChanged` das Dokument nicht fälschlich als geändert markieren.

**Abnahme** — `t12_close_request` prüft beide Wartemethoden, wiederholte Anfragen, Abbruch und erneutes Schließen mit zwei Fenstern. Das zweite Fenster bleibt bedienbar. `t07_windows` besteht unverändert. Im Editor alle drei Entscheidungen sowie einen abgebrochenen Speicherdialog und einen Schreibfehler prüfen. Nach erfolgreichem Speichern und erneutem Öffnen stimmt der Text einschließlich Unicode und Zeilenumbrüchen überein.

## M12 – Menüs und Tastenkürzel (geplant)

- Ein natives Dateimenü mit „Öffnen…“, „Speichern unter…“ und „Beenden“ ergänzen. Menü und Tastenkürzel lösen dasselbe `Command`-Ereignis mit lokaler Befehls-ID aus. „Beenden“ durchläuft die Schließprüfung aus M11.
- Strg+O und Strg+Umschalt+S nur für das aktive Fenster auswerten. Deaktivierte Befehle sperren auch ihr Kürzel. Standardkürzel des Textfelds und die Tab-Navigation erhalten.

**Abnahme** — `t13_commands` prüft genau ein Ereignis pro Auslösung, gleiche Befehls-IDs in zwei Fenstern, deaktivierte Befehle und die Trennung von Buttonklicks. Im Editor den gesamten Ablauf per Tastatur einschließlich Abbruch durchspielen und die Mindestgröße mit Menü prüfen.

## Vorgehen

Jeden Meilenstein einzeln abnehmen. Automatisierbare Fälle unter `tests/conformance/gui/runtime` ergänzen und bisherige Tests erneut ausführen. Für visuelle Prüfungen die getestete Windows-Konfiguration und das Ergebnis festhalten.

Ab M9 jeweils alle Laufzeittests mit `cresc` und `crescc` sowie alle Beispiele mit `cresc check` und `crescc build` prüfen. Bei der Sichtprüfung des Editors die offenen Fälle aus M4, M7 und M8 mitführen. Dazu gehören reale 150 % und 200 % Skalierung, ein Wechsel des Windows-App-Designs und hoher Kontrast. Simulierte DPI-Wechsel und echte Desktop-Prüfungen getrennt dokumentieren.
