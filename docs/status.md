# Umsetzungsstand

Stand: 2026-11-13. Plan: [plan.md](plan.md). Dieses Dokument wird bei jedem Meilenstein aktualisiert.

## Überblick

| Meilenstein | Inhalt | Stand |
|---|---|---|
| M0 | Unterlagen (aktuelle PDFs von st.com), BNE/TXEN-Verdrahtung am Master-PCB prüfen | **offen** (User) |
| M1 | Registermap, Frame/CRC, Timing, Test-Infrastruktur | ✅ fertig |
| M2 | Simulator, Link-Layer, Registerzugriff mit Shadow | ✅ fertig |
| M3 | Konfiguration, Chain-Start/Recovery, Messungen | ✅ fertig |
| M4 | Balancing, GPIO, Strom/Coulomb Counter, Grenzwerte | ✅ fertig |
| M5 | Diagnose, Selbsttests, Trimming, NVM | ✅ fertig |
| M6 | C++-Wrapper, Einsteiger-Doku, Beispiele, Trace-Recorder, HIL-Tests | ✅ fertig |
| M7 | AMS-Migration (Submodul, SPC58-Port, `BMS63EN_lib.cpp`, Feature-Flag) | ✅ umgesetzt (AMS-Branch `feat/l9963e-lib`, Flag standardmäßig aus) |
| M8 | Dual Access Ring: zweiter L9963T oben, Routing pro Device, automatisches Failover ([ring.md](ring.md)) | ✅ im Simulator (v0.10.0), Hardware offen |
| HW | Hardware-Tests jeder Funktion | ⏳ nach M7, durch den User |

## Testergebnis (lokal, Windows/MinGW GCC 13)

| Testart | Ergebnis |
|---|---|
| Unity Unit-Tests (`test/unit`) | 48 Tests, alle grün |
| Unity Simulator-Tests (`test/sim`) | 101 Tests, alle grün (inkl. Trace-Replay, Review-Befunde und 13 Dual-Ring-Tests, Stand 2026-12-01) |
| C++-Wrapper (`test/cpp`) | 6 Tests, alle grün (`-std=c++11 -fno-exceptions -fno-rtti`) |
| HIL-Tests gegen den Simulator (`test/hil`) | 8 Tests, alle grün |
| Linux (WSL Ubuntu) mit ASan/UBSan | alle Tests grün, Beispiele bauen |
| Python-Referenzmodell + Hypothesis (`test/py`) | 11 Property-Tests (je bis 5000 Fälle), alle grün |
| Fuzzer `fuzz_frame` (Standalone) | 1 000 000 Eingaben ohne Invariantenverletzung |
| Zeilenabdeckung frame/timing/common | 100 % (Stand M1) |
| Big-Endian-Build PowerPC GCC 4.9.4 (`make cross`) | ohne Warnung (`-Wall -Wextra -Werror -pedantic -Wconversion`), inkl. Trace-Recorder und C++-Wrapper (g++ 4.9) |
| MISRA C:2012 (cppcheck) | läuft nur in der Linux-CI (lokales cppcheck von Strawberry ist defekt) |

CI: `.gitlab-ci.yml` ohne Runner-Tags; der Gruppen-Runner `tets187` (Docker) übernimmt die Jobs,
sobald er online ist. Bis dahin bleiben Pipelines auf „pending“.

AMS-Seite (Branch `feat/l9963e-lib`): Firmware baut mit `USE_L9963E_LIB` an und aus warnungsfrei
(PowerPC GCC 4.9.4); 11 GoogleTest-Fälle prüfen die AMS-Fassade `BMS63EN_lib.cpp` gegen den Simulator.

## Modulübersicht

| Header | Inhalt |
|---|---|
| `l9963e.h` | Sammel-Header, nur diesen einbinden |
| `l9963e_port.h` | Plattform-Interface: `spi_xfer`, `time_us`, optional Pins/Delay/Lock/Log |
| `l9963e_config.h` | zentrale Konfiguration in physikalischen Einheiten, `l9963e_config_default/validate` |
| `l9963e_core.h` | Handle, Transaktionen, Registerzugriff, Shadow, Bursts, Statistik |
| `l9963e_chain.h` | Chain-Start (nicht-blockierend), Recovery, Konfiguration schreiben, Frequenzwechsel, Sleep, Reset |
| `l9963e_meas.h` | Konvertierung, Zellen (Burst 0x78), GPIO/NTC, Burst 0x7B |
| `l9963e_bal.h` | Balancing manuell/timed, Silent Balancing, Status |
| `l9963e_gpio.h` | GPIO-Modus, Ein-/Ausgänge, OT/UT-Grenzen, Fehler |
| `l9963e_current.h` | Strom, Coulomb Counter, Überstromgrenzen |
| `l9963e_limits.h` | Zell-/Stack-/Balancing-UV-Grenzen zur Laufzeit |
| `l9963e_diag.h` | Fehler (Burst 0x7A), Latches löschen, Open-Wire, HWSC, PCB-Open, Fault-Line, Trimming, NVM |
| `l9963e_frame.h`, `l9963e_timing.h`, `l9963e_conv.h`, `l9963e_regs.h` | Bausteine (Frames/CRC, Timing-Modell, Umrechnungen, generierte Registermap) |

## Wichtige technische Entscheidungen (mit Begründung)

1. **Kein „zweimal senden“.** Transaktionen laufen als Out-of-Frame-Pipeline (n Zugriffe = n+1
   Frames). Die letzte Antwort wird mit TXEN=0, einem CRC-ungültigen Dummy-Frame (L9963T ohne TXEN)
   oder einem NOP (direktes SPI, vom DS vorgeschrieben) abgeholt.
2. **Inter-Frame-Delay aus DS-Formel (20)** mit Faktor 1,5. Die Pause gehört zum gesendeten Frame;
   gewartet wird nur die Restzeit. Nach einem Frequenzwechsel gilt automatisch noch die alte Pause.
3. **Rolling Counter (DS §4.11.24)** standardmäßig an: Jede Antwort muss das Bit ihres Kommandos
   spiegeln. Erkennt verschobene/alte Antworten. Abschaltbar über `cfg.chain.rolling_counter`
   (falls die Hardware es wider Erwarten nicht unterstützt).
4. **Resync ohne neue Antworten.** Eine verschobene L9963T-RX-Queue lässt sich nicht mit
   Kommandos reparieren (jedes Kommando erzeugt genau eine Antwort). Geleert wird mit TXEN=0 bzw.
   CRC-ungültigen Dummy-Frames.
5. **GSW-Fehlerbit ist Gerätestatus,** kein Kommunikationsfehler: Lesen gelingt, das Bit wird pro
   Device in `l9963e_gsw_faults()` geführt.
6. **Chain-Start mit Probe auf beiden Frequenzen** + Soft-Reset (SW_RST+GO2SLP in einem Frame):
   löst den Forum-Fall „Init nach MCU-Reset liefert 0xFF“.
7. **Broadcasts werden hinter dem L9963T nicht quittiert** → `l9963e_config_apply()` liest die
   komplette Konfiguration zurück und vergleicht sie mit dem Shadow.
8. **Frequenzwechsel per Broadcast** (L9963T-Pin zuerst), danach Top-Device per Einzelschreiben:
   Einzelschreiben an alle würde die Chain mitten im Wechsel trennen.
9. **Read-Modify-Write trägt keine Kommando-Felder mit** (`bal_start/stop`, `trimming_retrigger`,
   NVM-Operationen), sonst würde z. B. jede Bal_1-Änderung das Balancing neu starten.
10. **Keine C-Bitfelder,** alle Register über generierte POS/MSK-Makros → endian-neutral.

## Abweichungen vom Plan

| Plan | Umsetzung | Grund |
|---|---|---|
| Unity + CMock | Unity + eigener Simulator als Port | CMock braucht Ruby (nicht installiert); der Simulator testet realistischer |
| MISRA lokal | nur in der CI | Strawberry-cppcheck 2.14 ist defekt (falscher Datenpfad, Segfault) |
| 3 Link-Strategien | 2 Modi (`PIPELINED`, `BNE`) + automatische Flush-Variante je Port | „TIMED mit TXEN“ ist ein Sonderfall von PIPELINED |
| Doku Deutsch? | Library-Doku Englisch, Plan/Status Deutsch | Library soll auch außerhalb des Teams nutzbar sein |

## Erkenntnisse aus Datenblatt und Referenzen

Siehe [errata.md](errata.md). Kurz:
- DS-Beispiel zur Inter-Frame-Formel weicht ~2 % von der eigenen Formel ab.
- Burst-Frame „MISO20“ in Tabelle 21 vermutlich falsch nummeriert.
- `VTREF_BIST_FAIL` ist laut ST der VTREF-Comparator-BIST.
- **Squadra-Library:** Burst-Layouts 0x7A Frame 1 und 0x7B Frame 14 falsch (Bitreihenfolge).
- **ST-AutoDevKit-Treiber:** u. a. invertierte Masken per OR, `SPIQueuedAccess` sendet nur einen
  Frame, falsches Zweierkomplement, CELL12-Schwelle im CELL11-Feld, NSLAVE/TXAMP vertauscht.
- **AMS-Code:** schreibt die Read-only-Felder TimedBalTimer/WDTimedBalTimer; `commtimeout_t`
  kennt nur 3 von 4 Werten; `AMS_TranslateBalMask` Präzedenzfehler; `if (!conv && false)`.

## Offene Punkte / benötigt vom User

- Aktuelle PDFs von st.com in `ams-master/datasheets/` (Datenblatt-Revision > 12?, Errata, ANs).
- BNE (L9963T Pin 8) liegt am Master-PCB auf PA2, das AutoDevKit aber als Push-Pull-Ausgang
  konfiguriert (Gegeneinandertreiben mit dem L9963T). Bis PA2 als Eingang konfiguriert ist, nutzt
  der AMS-Port BNE nicht. TXEN (PA4) wird genutzt.
- Hardware-Tests nach M7 (Testmatrix [test-matrix.md](test-matrix.md)).

## M7 im AMS (Branch `feat/l9963e-lib`)

| Datei | Inhalt |
|---|---|
| `lib/l9963e-lib` | dieses Repo als Submodul, Quellen über `user.mak` |
| `source/config/L9963Config.cpp` | zentrale Konfiguration aus `config.h`/`thresholds.h`/`features.h` |
| `source/wrapper/L9963Port.cpp` | SPC58-Port: `SPID6`, TXEN/ISOFREQ/DIS/FAULT, `System`-Zeit |
| `source/wrapper/BMS63EN_lib.cpp` | komplette `BMS63EN::`-API mit der Library, hinter `USE_L9963E_LIB` |
| `test/test_bms/test_l9963e_lib.cpp` | Host-Test der Fassade gegen den Simulator |

Neu in der Library dafür: `l9963e_go_to_sleep(dev)` (GO2SLP an ein einzelnes Device).
Details und Funde für die Hardware-Tests: `docs/l9963e-lib.md` im AMS. Die HIL-Tests der
Library laufen im AMS über das LV-Testmenü (Taste `4`, mit `USE_L9963E_LIB`).

## Review (2026-11-13)

Ein unabhängiger Review-Agent hat Library und AMS-Migration geprüft (kein kritischer Befund).
Umgesetzt:

| Befund | Umsetzung |
|---|---|
| H1 TXEN-Setup-Zeit vor NCS (L9963T DS13590 §3.2.1.6) | `caps.pin_setup_ns` (Default 2 µs), Pin vor der Inter-Frame-Wartezeit umschalten; Simulator prüft die Setup-Zeit |
| H2 Rolling Counter nur im Simulator belegt | Selbsterkennung: erzwungen nach 8 gespiegelten Antworten, sonst automatisch aus mit Warnung (Errata E7) |
| H3 Sleep-Balancing (beide Wege) | wird im AMS nicht genutzt (Entscheidung 14.11.2026, normales Balancing reicht); Befund im AMS dokumentiert (DS §4.7.3.1), Timed-Balancing ohne Zellzeiten wird abgelehnt |
| M1 20-µs-Zeitbasis des AMS | `caps.time_res_us`, AMS-Port setzt 20 |
| M2 `l9963e_init` treibt TXEN nicht | Init treibt TXEN high und ISOFREQ low |
| M3 doppelter Start im AMS | `writeConfig()`/`start()` behalten eine laufende Chain (nur Config schreiben + prüfen) |
| M4 späte Burst-Frames | leere Queue-Frames werden nachgelesen statt den Burst zu verwerfen |
| N1, N2 | Errata E6 (CRC über Bit 39..6), BNE-Kurzschlusserkennung dokumentiert |
| N4 | Timeout in `tryStartUpWKUP` überlauffest |

Offen bzw. bewusst so gelassen: N5 (`System::delayTicks` im AMS, vorbestehend), N6 (Broadcast-Antwort
hinter dem L9963T wird ohne Prüfung akzeptiert, das Zurücklesen deckt es ab).

## Re-Review (2026-11-13)

Zweiter Durchgang, kein hoher Befund. Umgesetzt:

| Befund | Umsetzung |
|---|---|
| R1 HIL-Tests liefen mit `l9963e_config_default()` | optionaler Hook `hil_app_config()` (`-DHIL_APP_CONFIG=1`); das AMS übergibt `L9963Config::fill()` |
| R2 Rolling-Counter-Erkennung | Abschalten erst bei ≥ 4 Fehlversuchen **und** ≥ 50 % Fehlerquote; sichtbar in `l9963e_stats_t.rc_disabled`; `config_update` lässt eine abgeschaltete Prüfung aus |
| R3 Wake-up-Wartezeit ohne Zeitauflösung | Mindestzeiten und Timeouts rechnen `caps.time_res_us` ein |
| R4 AMS `start()` ohne Rückfall | laufende Chain wird nur zurückgelesen; antwortet sie nicht (z. B. nach dem Comm-Timeout eingeschlafen), folgt der volle Start |
| R5 Errata-Text zur Zeitbasis | korrigiert |
| R6 `int` ≥ 32 Bit | wird beim Build geprüft und ist dokumentiert |

## Erster Prüfstand (2026-11-17, Master V6 + 2 Slaves)

Alle 14 HIL-Tests bestanden (Details: HW-Spalte in [test-matrix.md](test-matrix.md)). Kein einziger
Kommunikationsfehler über die ganze Laufzeit; der Rolling Counter wird gespiegelt. Gefunden und
behoben:

| Fund | Ursache | Fix |
|---|---|---|
| Timed Balancing endete nach 4 s statt 8 s | `l9963e_bal_set_time` rechnete im Raster der Konfiguration (512 s), das Device lief per `bal_set_mode(dev)` auf 4 s | `273cc43`: Raster des Device aus dem Shadow von BAL_2 |
| Silent Balancing abgelehnt (`ERR_STATE`) | `l9963e_bal_set_silent` prüfte nur den Modus der Konfiguration | `c4ffa49`: Modus des Device |
| Silent-Balancing-Test erwartete ONGOING nach dem Wecken | DS 4.1.5: jedes Weck-Frame beendet Silent Balancing | `50140d8`: Test + Simulator nach DS |
| Fault-Eingang am Master invertiert | Optokoppler auf Master V6 | AMS-Port invertiert (`L9963Port.cpp`), Library unverändert |

## Nächste Schritte

1. Oszilloskop: TXEN → NCS ≥ 1,4 µs, Inter-Frame-Abstand slow/fast, Bitrate; Stromaufnahme im Sleep.
2. Dual Access Ring über den zweiten L9963T (ISOSPI2, DSPI 7) – eigenes Paket.
3. Echte Traces der Hardware als Regressionstests unter `test/traces/` ablegen.
