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

## M5 – Auswahl und Dialoge

- Checkbox und Auswahlliste mit lesbarem Zustand und Änderungsereignissen ergänzen. Danach einen Dateiauswahldialog mit Besitzerfenster anbinden.

**Abnahme** — Ein Einstellungsbeispiel liest die Auswahl aus. Tests prüfen Zustandswechsel. Beim Dialog werden Auswahl, Abbruch und Fehler unterschieden und Unicode-Pfade korrekt übernommen.

## M6 – Mehrere Fenster

- Eine gemeinsame Ereignisschleife für Fenster desselben UI-Threads entwerfen. Ereignisse eindeutig einem Fenster zuordnen und festlegen, wann die Anwendung endet.

**Abnahme** — Zwei Fenster mit gleichen lokalen Widget-IDs reagieren unabhängig. Das Schließen eines Fensters lässt das andere bedienbar. Nach dem letzten Fenster endet die Schleife ohne weiteren Klick.

## Vorgehen

Jeden Meilenstein einzeln abnehmen. Automatisierbare Fälle unter `tests/conformance/gui/runtime` ergänzen und bisherige Tests erneut ausführen. Für visuelle Prüfungen die getestete Windows-Konfiguration und das Ergebnis festhalten.
