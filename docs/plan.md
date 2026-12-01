> **Freigegebener Projektplan** (2026-11-12). Dieser Plan ist die Grundlage der Library und der
> AMS-Migration. Der laufende Umsetzungsstand steht in [status.md](status.md); Abweichungen vom
> Plan sind dort begruendet.

# Plan: Eigene, hardwareunabhängige L9963E-Library (`l9963e-lib`)

## Context

Das AMS (`ams-master`, SPC58EC, GCC 4.9.4 PowerPC VLE, gnu++11, Big Endian) spricht die L9963E-Slaves heute über die AutoDevKit-Komponente `components/aek_pow_bms63en_component_rla` an. Für den L9963T kommt `aek_com_isospi1_component_rla` dazu. Probleme:

- **Generiert und nicht committet**: Die Komponente wird bei jeder Code-Generierung überschrieben. Eigene Robustheitslogik musste deshalb schon nach `source/wrapper/L9963Frame.hpp` ausgelagert werden.
- **Fest an SPC5 gebunden**: `spi_lld_*`, `pal_lld_*`, `osalThreadDelayMilliseconds` und das globale `AEK_POW_BMS63EN_Drv`. Auf dem Host ist der Treiber nicht testbar. Getestet wird nur ein Fake (`test/wrapper/BMS63EN.cpp`).
- **Timing ist undurchsichtig**:
  - Das Inter-Frame-Delay steckt versteckt in DSPI-CTAR-Dividern (`DT_DIV512`/`DT_DIV4096` in `spi_lld_cfg.c`).
  - Das Out-of-Frame-Protokoll wird durch „zweimal senden" gelöst (`BMS63EN.cpp:544-545`, „flush" + „answer").
  - Bursts warten blind fest 400 µs bzw. 3 ms (`BMS63EN.cpp:736-749`).
- **Keine Fehlerrückgaben**: RX-CRC, GSW und Adress-Echo werden nicht geprüft. Burst-Fehler werden verschluckt.
- **Echte Bugs in der ST-Komponente**:
  - Invertierte „Null"-Masken werden per OR gesetzt (`id.c:434/458`).
  - `SPIQueuedAccess` sendet nur den ersten Frame.
  - Strom wird mit falschem Zweierkomplement berechnet (`id.c:555`).
  - CELL12 schreibt das Feld von CELL11 (`id.c:1591`).
  - NSLAVE und TXAMP sind im ISOSPI-cfg vertauscht.
  - Die Wakeup-Schleife hat kein Timeout.
  - Die Open-Wire-Diagnose nutzt `&&` statt `&` und blockiert 2,3 s.
- **AMS-eigene Bugs**:
  - `AMS_TranslateBalMask` hat einen Präzedenzfehler.
  - In `BMS63EN.cpp:984` steht `!conv && false`.
  - `getSlaveID` liest ohne Pipeline-Flush.
  - `SetWdTimeBalTimer`/`SetTimedBalTimer` schreiben **Read-only**-Felder (DS S. 103).
  - `commtimeout_t` kennt nur 3 der 4 Werte; `CommTimeout` ist 2 Bit breit.

**Referenz-Libraries:**

- **Squadra Corse PoliTO** (`squadracorsepolito/L9963E_lib`, Beer-Ware):
  - Brauchbar: HAL über Funktionszeiger, Registermap 0x01–0x5C inkl. NVM, BNE/TXEN-Ansatz.
  - Nicht übernehmen: Bitfelder setzen Little Endian voraus (bricht auf PowerPC), kein Kontext-Pointer, alles blockiert, nur dünne API, mehrere Bugs.
- **antoniocapone/l9963-open** (Unlicense, Stand 03/2026): früher Ableger der Squadra-Lib mit denselben Strukturschwächen.
  - Kritische Bugs: Read-Werte werden nie zurückgegeben, die Dev-ID-Schleife ist wirkungslos.
  - Brauchbar als API-Ideen: FSM-Status-Enum, ADC-Filterzeiten-Enum, Fine-Balancing-Zeiten, Silent-Balancing-Option, Strom synchron vs. asynchron.

**Ziel:** eine eigene Library mit C99-Kern und C++11-Wrapper als eigenem Repo/Submodul.
- Deckt **alle** L9963E-Features und die L9963T-Ansteuerung ab, mit vollem Registerzugriff.
- Timing und Out-of-Frame-Protokoll **sauber und aus dem Datenblatt hergeleitet**.
- **Eine einfache zentrale Konfiguration.**
- **Gute Dokumentation.**
- Die Plattform wird nur über einen schmalen SPI/Pin/Zeit-Wrapper angebunden.
- Host-Tests laufen mit einem Chip-Simulator; danach wird per Feature-Flag ins AMS migriert.

**Entscheidungen des Users:** C99-Kern + C++-Wrapper, eigenes Repo als Submodul, Umfang Library + Tests + AMS-Migration.

## Recherche-Ergebnisse, die das Design bestimmen

- **Inter-Frame-Delay (DS §6.11.5, S. 159–160, Formel 20)**:
  - `T_IF_min = 2·[N·(T_wire + T_ins) + 41·T_bit] + T_answer`
  - `T_wire = 3,335 ns·√εr·L[m]`, `T_ins = T_bit/3`
  - `T_answer` = 4,5 µs (fast) bzw. 9 µs (slow), DS S. 26
  - ST empfiehlt **×1,5**. Beispiel: 14 Devices, 2 m → 60 µs fast / 425 µs slow.
  - Nach einem Frequenzwechsel muss der nächste Frame noch mit dem **alten** Delay gesendet werden.
- **Out-of-Frame (DS §4.2.4)**: Die Antwort auf Frame N kommt in Frame N+1. READ braucht dasselbe Inter-Frame-Delay wie WRITE.
- **Burst (DS §4.2.4.2)**:
  - Ablauf: Kommando-Frame → Warten (400 µs fast / 3 ms slow) → Zwischenframes mit NCS low und MOSI = Dummy (0) → der **letzte MOSI muss ein gültiges Kommando sein**, er wird ausgeführt.
  - Frame-Nummern 0x02..0x14. 0x78 = 18 Frames, 0x7A = 13, 0x7B = 14.
- **L9963T (DS13590 Rev 4, §3.4)**:
  - TX-Queue mit **3 Frames**, RX-Queue mit **20 Frames**.
  - **BNE** = RX-Queue nicht leer.
  - **TXEN low** beim Frame-Start bewirkt, dass SDI verworfen wird. So lässt sich die RX-Queue lesen, ohne ein neues Kommando auszulösen.
  - Das L9963T fügt selbst `ISO_TX_IF` (2,8 µs fast / 9,1 µs slow) zwischen gequeuten Frames ein.
- **Frequenz-/Amplitudenwechsel (L9963T §4.4)**:
  - Erst den ISOFREQ- bzw. TXAMP-Pin setzen, **dann** `iso_freq_sel`/`out_res_tx_iso` per Kommando schreiben. Dann geht kein Frame verloren.
- **Forum: Init nach MCU-Reset liefert 0xFF**:
  - Ursache: ISO_FREQ-Mismatch. Die Chain läuft noch auf fast, der L9963T-Pin fällt nach dem Reset per Pull-down auf slow.
  - Folge für die Library: Probe-/Recovery-Routine, die beide Frequenzen testet.
- **Forum: Burst lieferte 17 statt 18 Frames.** Frame-Index prüfen und fehlende Frames als Fehler melden; keine veralteten Werte stehen lassen.
- **Datenblatt-Tippfehler** `VTREF_BIST_FAIL`; Bit-Kollision `ADC_FILTER_SLEEP`/`ADC_FILTER_CYCLE` in der ST-Map. Beides im Register-YAML dokumentieren.

## Architektur

```
l9963e-lib/                         (GitLab: software/accumulator-management-system/l9963e-lib)
  include/l9963e/
    l9963e.h            Umbrella: Handle, Init, API
    l9963e_config.h     Runtime-Konfiguration (eine Struct) + L9963E_CONFIG_DEFAULT
    l9963e_port.h       Plattform-Interface (HAL) mit void* ctx
    l9963e_regs.h       GENERIERT: Adressen, POS/MSK, DEFAULT, Enums je Feld (endian-neutral)
    l9963e_frame.h      Frame-Encode/Decode, CRC6, Validierung (pure)
    l9963e_timing.h     Timing-Modell (Formel 20 etc.)
    l9963e_types.h      Statuscodes, Fehler-/Diagnose-Typen
    l9963e_conv.h       Rohwert <-> physikalisch
    l9963t.h            Transceiver-Steuerung
  src/   frame.c timing.c link.c reg.c chain.c meas.c bal.c cc.c gpio.c diag.c nvm.c l9963t.c conv.c config.c
  cpp/   l9963e.hpp     header-only C++11-Wrapper
  tools/regsgen/        registers.yaml + gen.py -> l9963e_regs.h + docs/registers.md
  sim/   l9963e_sim.c/.h  Chain + L9963T-Modell als Port-Implementierung
  test/                 EIGENSTÄNDIGE Test-Suite (unabhängig vom AMS)
    vendor/             Unity + CMock (gepinnte Versionen)
    unit/               Unity-Tests je Modul (laufen auf Host UND Target)
    sim/                Simulator-Szenarien je Feature
    hil/                Target-Runner: dieselben Tests mit echtem Port + Testfall-Katalog
    traces/             mitgeschnittene HW-Traces (Replay-Regression)
    fuzz/               libFuzzer/AFL-Harnesses
    py/                 Python-Referenzmodell + pytest/Hypothesis (via cffi gegen libl9963e.so)
    Makefile            host / coverage / fuzz / mutation / misra / target-Targets
  docs/  (siehe Doku)   examples/spc5/  examples/stm32/  examples/linux-spidev/
  l9963e_user_cfg.h.template   (Compile-Time-Optionen)
```

### Schichten

1. **Frame** (`frame.c`, rein funktional, ohne I/O)
   - Shift-basiertes Encode/Decode, keine Bitfelder.
   - CRC6 über eine `const`-Tabelle, bitgleich zu `L9963Frame::computeCRC` und ST `SetUpSPIData`.
   - Validierung: CRC, PA, Dev-Echo, Adress-Echo, GSW, Burst-Frame-Nummer.
2. **Timing** (`timing.c`)
   - Berechnet alle Wartezeiten aus der Config (siehe unten). Reine Funktionen, separat testbar.
3. **Link / Transaktionen** (`link.c`): das Herzstück, löst Inter-Frame-Delay und „doppeltes Senden".
4. **Register** (`reg.c`)
   - `read/write/rmw/broadcast/burst/batch`.
   - **Shadow-Cache** pro Device: RMW ohne zusätzlichen Read; der Cache wird beim Readback-Verify aktualisiert.
   - Raw-Zugriff als Escape-Hatch.
5. **Features** (chain/meas/bal/cc/gpio/diag/nvm)
   - Lange Abläufe sind **nicht-blockierende State Machines** (`*_start()` / `*_poll()`): Wakeup/Adressierung, Konvertierung, Open-Wire, Trimming.
6. **C++-Wrapper**
   - `L9963E::Chain`, `L9963E::Device`, `enum class`, typisierte Felder, fluent Config-Builder.
   - GCC 4.9-tauglich, ohne Heap/Exceptions/RTTI.

## Transport & Timing: elegant statt „zweimal senden"

**Prinzip:** Der Link-Layer modelliert das Protokoll explizit, statt es zu umgehen. Es gibt **einen** Mechanismus für alle Zugriffe: die **Transaktions-Queue mit Erwartungsliste**.

```c
l9963e_txn_t t;                       /* auf dem Stack, kein Heap */
l9963e_txn_begin(&h, &t);
l9963e_txn_read (&t, dev, L9963E_REG_VCELL1, &v1);
l9963e_txn_read (&t, dev, L9963E_REG_VCELL2, &v2);
l9963e_txn_write(&t, dev, L9963E_REG_BAL_1, val);
st = l9963e_txn_run(&t);              /* n Kommandos -> n Antworten, alle validiert */
```

- Jedes gesendete Kommando hinterlegt eine **Erwartung** (Dev, Adresse, Write-Echo, Zielpointer). Jede empfangene Antwort wird gegen die älteste Erwartung validiert und zugeordnet. Ein Einzel-Read ist nur eine Transaktion mit einem Element; es gibt **keinen Sonderfall** und kein „flush" im Anwendercode.
- **Drei Link-Strategien** wählt die Config automatisch nach den Pins, die die Plattform meldet:
  1. **`LINK_L9963T_BNE`** (bevorzugt): Kommandos mit TXEN=1 senden (≤ 3 in der TX-Queue des L9963T). Antworten werden **ereignisgesteuert** mit TXEN=0 aus der RX-Queue gelesen, sobald BNE high ist. Kein zweites Kommando, keine Blindwartezeit, natürliches Pipelining. Bursts: Kommando senden, dann 18/13/14 Frames per BNE abholen (RX-Queue fasst 20).
  2. **`LINK_L9963T_TIMED`** (TXEN steuerbar, BNE nicht verdrahtet): wie 1, aber die Abholzeit kommt aus dem Timing-Modell (`t_answer_ready`).
  3. **`LINK_OUT_OF_FRAME`** (direktes SPI oder L9963T ohne TXEN/BNE, heutiger AMS-Fall):
     - Klassisch nach DS §4.2.4: Frame k+1 trägt die Antwort auf Frame k.
     - Der Flush-Frame ist das **nächste echte Kommando der Queue**. Nur am Ende wird ein harmloser NOP-Read gesendet (definiertes Register, z. B. `DEV_GEN_CFG` des letzten Device), dessen Antwort verworfen wird.
     - n Reads kosten also n+1 Frames statt 2n.
     - Bursts nach DS: Zwischen-MOSI = 0, **letzter MOSI = gültiges Kommando**. Die Library nutzt dafür sinnvoll das nächste Queue-Kommando oder den NOP.
- **Inter-Frame-Delay als Deadline statt Sleep**: Der Link merkt sich `t_last_frame_end` (über `port.time_us`). Vor dem nächsten Frame wird nur die **Restzeit** bis `t_last + t_inter_frame` gewartet. Hat die Anwendung zwischendurch gerechnet, wird gar nicht gewartet. Optional kann die Plattform das Delay in Hardware erzeugen (`port.caps.hw_inter_frame = true`, z. B. DSPI-DT); dann wartet die Library nicht selbst.
- **Timing-Modell** (`timing.c`) aus Formel 20:
  - Eingaben: `n_devices`, `iso_freq`, `wire.length_m`, `wire.eps_r`, `safety_factor` (Default 1,5), DS-Konstanten (`T_bit`, `T_answer`, `ISO_TX_IF`).
  - Ausgaben: `t_inter_frame_us`, `t_answer_ready_us`, `t_burst_wait_us` (DS: 400 µs / 3 ms als Untergrenze), `t_wakeup_us`.
  - Jeder Wert ist per Config **überschreibbar** (0 = automatisch).
  - Beim Frequenzwechsel gilt automatisch die DS-Regel „nächster Frame noch mit altem Delay" und die L9963T-Reihenfolge (erst Pin, dann Register).
- **Fehlerbehandlung im Link**:
  - Konfigurierbare Retries pro Transaktion.
  - Zähler im Handle: `crc`, `echo`, `gsw`, `timeout`, `burst_missing`, `retries`.
  - Rückgabe `l9963e_status_t` mit Details (Device, Register, Ursache). Kein `void`, nichts wird verschluckt.

### Port-Interface (der „SPI-Wrapper", den die Plattform implementiert)

```c
typedef struct {
    void *ctx;
    /* Pflicht */
    l9963e_status_t (*spi_xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len, bool keep_cs);
    uint32_t        (*time_us)(void *ctx);                    /* monoton, Wrap erlaubt */
    /* optional (NULL = nicht vorhanden -> Library wählt Strategie entsprechend) */
    void (*delay_us)(void *ctx, uint32_t us);                 /* sonst busy-wait auf time_us */
    void (*pin_write)(void *ctx, l9963e_pin_t pin, bool lvl); /* TXEN, ISOFREQ, TXAMP, DIS, EN */
    bool (*pin_read)(void *ctx, l9963e_pin_t pin);            /* BNE, FAULT */
    void (*lock)(void *ctx);  void (*unlock)(void *ctx);
    void (*log)(void *ctx, l9963e_log_level_t lvl, const char *msg);
    l9963e_port_caps_t caps;  /* z.B. hw_inter_frame, has_bne, has_txen, max_xfer_len */
} l9963e_port_t;
```

`keep_cs` deckt das Burst-Muster „NCS low über mehrere Frames" ab. Damit braucht die Library kein separates CS-Callback und funktioniert auch mit Hardware-CS (DSPI PCS/CONT).

## Konfiguration: eine zentrale, einfache Config

**Runtime:** eine einzige `l9963e_config_t`
- Thematisch gegliedert, **physikalische Einheiten** statt Registercodes (mV, µs, m, Ω).
- Startpunkt ist `L9963E_CONFIG_DEFAULT` mit datenblatt-sicheren Defaults. Man überschreibt nur, was abweicht.

```c
static const l9963e_config_t ams_l9963e_cfg = {
    L9963E_CONFIG_DEFAULT_FIELDS,
    .chain    = { .n_devices = 10, .topology = L9963E_TOPO_SINGLE, .iso_freq = L9963E_ISO_FAST,
                  .comm_timeout = L9963E_COMM_TIMEOUT_2048MS, .wire = { .length_m = 0.5f, .eps_r = 2.25f } },
    .cells    = { .enabled_mask = 0x38FF },                     /* 11 von 14 Zellen */
    .adc      = { .filter = L9963E_ADC_FILTER_..., .tcycle = ..., .cyclic = false },
    .vcell    = { .uv_mV = 2800, .ov_mV = 4200 },
    .gpio     = { [0 ... 4] = L9963E_GPIO_NTC_RATIO(.ut_ratio = .., .ot_ratio = ..),
                  [5 ... 6] = L9963E_GPIO_NTC_RATIO(...) },     /* GPIO8/9 Bal-Widerstand */
    .balancing= { .mode = L9963E_BAL_MANUAL, .silent = false, .bal_uv_mV = ... },
    .faults   = { .mask1 = ..., .heartbeat = false, .faulth_en = false },
    .timing   = { .inter_frame_us = 0 /*auto*/, .safety_factor = 1.5f, .retries = 2 },
};
```

(Range-Initializer `[0 ... 4]` gibt es nur in GNU C. Die Doku zeigt deshalb auch die portable Variante, und der C++-Builder deckt beides ab.)

- `l9963e_config_validate(&cfg, &err)` prüft Bereiche und Abhängigkeiten, z. B. GPIO7 als Wakeup, Timed Balancing + Silent, Zellmaske mit ≥ 4 Zellen. Bei einem Fehler meldet sie **Feldnamen + Grund** als Text.
- `l9963e_config_apply(&h)` schreibt alles:
  - Gleiche Werte per **Broadcast**, Abweichungen pro Device über optionale Overrides `cfg.dev[i]`.
  - Readback-Verify, danach Shadow-Cache aktualisieren.
- Einzelne Laufzeitänderungen (z. B. Schwellen im Ladebetrieb) gehen über Setter und halten Config, Shadow und Chip konsistent.

**Compile-Time:** optionale `l9963e_user_cfg.h` für:
- `L9963E_MAX_DEVICES` (Speichergröße)
- `L9963E_ENABLE_NVM_WRITE` (Default aus)
- `L9963E_ENABLE_FLOAT` (Umrechnungen; sonst Festkomma)
- Assert- und Log-Hook

**C++:** `L9963E::Config` als fluent Builder (`.devices(10).isoFast().vcellLimits(2800, 4200)…`). Er erzeugt dieselbe C-Struct.

**AMS:** Alle L9963E-relevanten Werte stehen in **einer** Datei `source/config/l9963e_config.cpp`. Sie bedient sich bei `thresholds.h`/`config.h` und ersetzt die verstreute Logik aus `writeConfig()`, `setTempThresholds()` und `SetADCTcycle()`.

## Feature-Matrix (Ziel: alles aus DS13636)

| Bereich | Inhalt | Register / Burst |
|---|---|---|
| Chain / Kommunikation | Wakeup, Adressierung (CHIP_ID, FARTHEST_UNIT, ISOTX_EN_H), Dual Access Ring inkl. Richtungsumkehr, ISO_FREQ-/Amplitudenwechsel nach L9963T-§4.4-Sequenz, Lock ISOFREQ, Comm-Timeout (alle 4 Werte, Tab. 11), SW-Reset, GO2SLP, FSM-Status, **Erkennung wacher Chain + ISO_FREQ-Recovery** | DEV_GEN_CFG, FASTCH_BALUV, BAL_1, BAL_3, FSM |
| Messung | ADCV_CONV (TCYCLE, ADC_FILTER_SOC, GPIO_CONV, Terminations, HWSC, ADC_CROSS_CHECK), On-Demand/zyklisch/kontinuierlich, NCYCLE_PROG_1/2 (Cyclic Wakeup, Sleep), VCELLS_EN, d_rdy | 0x0D–0x0F, 0x1C |
| Spannungen | VCELL1–14, VSUMBATT, VBATTDIV, VTREF, TEMPCHIP – einzeln, Batch oder **Burst 0x78** | 0x21–0x2E, 0x40/41, 0x4C, 0x3B |
| GPIO / NTC | GPIO3–9 AI/DI/DO, ratiometrisch/absolut, OT/UT je GPIO, GPO/GPI, GPIO7-Wakeup, Fast-Charge-OT, **Burst 0x7B** | 0x13–0x1B, 0x34–0x3A, 0x47 |
| Strom / Coulomb Counter | CSA, IBATTERY synch/calib, CC an/aus/reset/lesen (Vorzeichen korrekt, echte COULCNTRTIME), OVC normal/sleep, Sense-Open | 0x1F/0x20, 0x2F–0x33 |
| Balancing | Manuell/timed, Timer je Zelle (coarse/fine), Start/Stop (10/01-Kodierung), Status + Timer **lesen** (RO), **Silent Balancing**, BAL-UV, Even/Odd | BAL_1..8, 0x10/0x11, FASTCH_BALUV |
| Schwellen | VCELL UV/OV, VSUM, VBATT Warn/Crit, GPIO OT/UT, CSA – in physikalischen Einheiten | 0x0B, 0x0C, GPIOx_THR, 0x1F |
| Fehler / Diagnose | FAULTS1/2, VCELL_UV/OV, VGPIO_OT_UT, VCELL_BAL_UV, CELL_OPEN, BAL_OPEN/SHORT, BIST (MUX/COMP/OPEN/GPIO), FAULTMASK/2, GSW, FaultH/FaultL/Heartbeat, **Burst 0x7A**, Open-Wire nicht-blockierend, HWSC-Ergebnis, Mapping auf die Safety-Mechanismen (DS Tab. 54) | 0x1D/0x1E, 0x3C–0x4B |
| NVM / Trimming | NVM_RD, Trimming-Retrigger, first_wup_done; NVM-Write nur mit Compile-Flag + Unlock | 0x4D–0x5C |
| L9963T | DIS (Sleep/Wakeup), ISOFREQ, TXAMP, TXEN, BNE, FAULT; NSLAVE/CPOL/CPHA/SPICLKFREQ werden nur dokumentiert, da Hardware-Strap | – |
| Umrechnung | Zelle/VSUM/VBATTDIV/GPIO/Strom/Chiptemperatur (Faktoren gegen DS Tab. 39/40/41/48 verifiziert), NTC über eine Nutzer-LUT bzw. einen Callback (AMS behält `BMS63EN.cpp:38-140`) | – |

**Registermap:** wird selbst aus `registers.yaml` generiert (Masken/Shifts, Felder mit RO/RW, Reset-Wert, DS-Seite). Daraus entstehen der Header **und** `docs/registers.md`. Ein Unit-Test gleicht Adressen und Feldnamen gegen Squadra- und ST-Header ab. Squadra-Code dient nur als Referenz; falls Code übernommen wird, bleibt der Beer-Ware-Header erhalten.

## Dokumentation

- **Doxygen an jedem öffentlichen Symbol**, immer mit DS-Referenz (§, Tabelle, Seite), Einheiten und Fehlerfällen. Der CI-Build läuft mit `WARN_AS_ERROR`; das Ergebnis wird als HTML-Artefakt bzw. auf GitLab Pages veröffentlicht.
- `docs/` im Library-Repo:
  - `README.md`: Was ist das, Quickstart (≈ 30 Zeilen bis zur ersten Zellspannung), Feature-Übersicht.
  - `porting.md`: Port implementieren, Pins und Caps, Beispiele SPC5/STM32/Linux-spidev.
  - `configuration.md`: jedes Config-Feld mit Einheit, Default, Bereich, DS-Referenz und Beispielen.
  - `timing.md`: Out-of-Frame, Inter-Frame-Formel mit Rechenbeispiel, die drei Link-Strategien, Burst-Ablauf, L9963T-Queues, Frequenzwechsel. **Sequenzdiagramme** (Mermaid).
  - `features.md` und `diagnostics.md`: Feature → API, Safety-Mechanismen → API/Flags.
  - `registers.md`: generiert aus dem YAML.
  - `migration-from-st.md`: Tabelle ST-Funktion → neue Funktion, plus Hinweise zu den ST-Bugs.
  - `errata.md`: Datenblatt-Ungereimtheiten und Forum-Erkenntnisse mit Quellen.
  - `testing.md`: Teststrategie, wie man jede Testart lokal startet, wie man HIL auf neuer Hardware aufsetzt, wie Traces aufgenommen werden; dazu `test-matrix.md`.
  - `CHANGELOG.md` (SemVer).
- Im AMS: `source/wrapper/README.md` und `BMS63EN.md` aktualisieren und auf die Library-Doku verweisen.

## Umsetzung in Meilensteinen

0. **Unterlagen sammeln.** Der User lädt die PDFs von st.com herunter; der Server ist von hier nicht erreichbar.
   - Ablage: `ams-master/datasheets/` und gespiegelt in `l9963e-lib/docs/reference/` (falls lizenzrechtlich ok, sonst nur Links).
   - Benötigt: aktuellstes L9963E-Datenblatt (lokal: Rev 12, 11/2022), L9963T-Datenblatt (lokal: Rev 4, 07/2022), Errata, Application Notes, Safety Manual, sonstige Dokumente unter „Documentation".
   - Zusätzlich bei ST anfragen: BMSCHAIN-Treiber (`AEK_POW_BMS63CHAIN_node_getFastMeas`) als Referenz für Bursts.
   - Prüfen: Sind **BNE** (L9963T Pin 8) und **TXEN** auf der verwendeten Master-Hardware am MCU angeschlossen? (Schaltpläne in `datasheets/PCBs/`; in `BMSPins.hpp` ist `txen` als Ausgang definiert, BNE nicht.) Das entscheidet nur, welche Link-Strategie das AMS standardmäßig nutzt. Die Library unterstützt alle drei.
1. **M1 – Fundament + Test-Infrastruktur**:
   - Repo mit Unity/CMock, Makefile-Targets, CI-Grundgerüst (Build-Matrix, MISRA-Check, Coverage).
   - **Python-Referenzmodell** (CRC, Frames, Timing) zuerst; es liefert die Golden Vectors.
   - `regsgen` + `registers.yaml` (0x01–0x5C, Burst-Layouts), `frame.c`, `timing.c`.
   - Golden Vectors zusätzlich aus `test_l9963frame.cpp` und ST `SetUpSPIData`; Timing-Test gegen das DS-Rechenbeispiel (38,25 µs / 282 µs).
   - Erste Fuzz-Harness für den Frame-Parser.
2. **M2 – Simulator + Link**:
   - `sim/` modelliert N Chips plus L9963T mit TX(3)/RX(20)-Queues, BNE/TXEN, Out-of-Frame, Bursts, Broadcast, Comm-Timeout, ISO_FREQ-Mismatch und Prüfung der Inter-Frame-Verletzung. Der Simulator meldet zu kurze Delays.
   - Fehlerinjektion.
   - `link.c` mit allen 3 Strategien, `reg.c` mit Shadow-Cache.
   - Port-Decorators **Recorder/Replay** für Traces; Fuzz-Harness für Link und Burst.
3. **M3 – Config + Chain + Messung**: `config.c` (validate/apply), Wakeup/Adressierung als State Machine mit Timeout, Recovery nach MCU-Reset, Konvertierung, Burst-Reads, Umrechnung.
4. **M4 – Balancing, GPIO, Coulomb Counter, Schwellen.**
5. **M5 – Diagnose & NVM**: Fault-Register, BIST, Open-Wire-State-Machine, HWSC, Masks, NVM-Read/Trimming.
6. **M6 – C++-Wrapper, komplette Doku, Beispiele, CI-Ausbau**:
   - Nightly Lang-Fuzz + Mutation Testing.
   - HIL-Runner (`test/hil/`) mit SPC5-Port als erstem Target.
   - Testmatrix vollständig.

Querschnitt für alle Meilensteine: Jede neue Funktion kommt mit Unity-Test, Simulator-Szenario, Eintrag in der Testmatrix und Doxygen-Doku. Erst dann gilt sie als fertig.
7. **M7 – AMS-Migration**:
   1. Submodul `lib/l9963e-lib` einbinden (Muster: `spc5-canflash` in `.gitmodules`). Quellen und Include-Pfad über `user.mak`, weil das Makefile generiert wird.
   2. Port `source/wrapper/L9963Port.hpp/.cpp`:
      - `spi_xfer` → `spi_lld_exchange(&SPID6, …)` auf DSPI5 mit HW-CS. `keep_cs` über PUSHR_CONT/separates CTAR.
      - Pins über `Pins::out_isospi` (freq, dis, txen) bzw. `pal_lld_*`.
      - `time_us` über STM/`System`.
      - `lock` = NULL; nur Core 1 greift auf die Slaves zu.
      - Die heutigen DSPI-DT-Divider auf das Minimum setzen; das Inter-Frame-Delay regelt dann die Library.
   3. Zentrale Config `source/config/l9963e_config.cpp`.
   4. Feature-Flag `USE_L9963E_LIB` in `features.h`. `source/wrapper/BMS63EN_lib.cpp` implementiert **dieselbe `BMS63EN::`-API** (`BMS63EN.hpp` bleibt die Schnittstelle). `BMSSlave`, `BMSStack` und `BMSRoutine` bleiben unverändert; `BatteryModule[]` wird weiter befüllt.
      - `tryStartUpWKUP` → Chain-State-Machine
      - `FastReadAllVoltages`/`FastReadAllTemperatures` → Burst 0x78/0x7B
      - `setSPISpeed` + `ConfigSlaveSpeedAll` → `l9963e_set_iso_freq()` (eine Funktion, korrekte Reihenfolge)
      - Balancing, Faults und Schwellen 1:1
   5. `L9963Frame.hpp` entfällt; der Test wandert in die Library.
   6. AMS-Host-Testvariante: `BMS63EN_lib.cpp` + Simulator statt Fake. Zusätzlich ein Build mit `-std=gnu++11`.
   7. AMS-Bugs aus dem Context mitbeheben: RO-Timer-Setter entfernen bzw. zu Gettern machen, Präzedenzfehler, `&& false`, getSlaveID, Comm-Timeout-Enum.
   8. Erst wenn jede Funktion laut Testmatrix auch auf Hardware abgehakt ist: Flag als Default setzen, die ST-Komponenten in AutoDevKit (`configuration.xml`) entfernen. Die DSPI-Konfiguration bleibt.

## Verifikation

**Grundsatz:**
- Alles, was sich in Software testen lässt, **wird** in Software getestet.
- **Jede öffentliche Funktion** wird zusätzlich auf Hardware geprüft.
- Eine **Testmatrix** (`docs/test-matrix.md`) führt pro Funktion den SW-Test und den HW-Test-Status.

**Die Library hat eine eigene, vom AMS unabhängige Test-Suite** in `l9963e-lib/test/`.
- **Framework**: **Unity + CMock** in reinem C. Dieselben Tests laufen auf dem Host und unverändert auf jedem Target.
- **Mocking**: CMock mockt den Port für Fehlerpfade, der Simulator liefert das Verhalten.
- **Nur der C++-Wrapper** wird zusätzlich mit kleinen Unity-Tests aus einer `.cpp` heraus geprüft.
- Das AMS ist nur **ein** Nutzer: Seine bestehende GoogleTest-Suite testet die Integration (`BMS63EN_lib.cpp` + Port + Simulator) separat.

### Software-Tests (vollständig, automatisiert in der Library-CI)

- **Build-Matrix**:
  - Kern mit `-std=c99 -pedantic -Wall -Wextra -Werror`, Wrapper mit `-std=gnu++11 -fno-exceptions -fno-rtti`.
  - Cross-Compile mit `ppc-freevle-eabi-gcc` 4.9.4 (Big Endian).
  - Doxygen ohne Warnungen.
- **Unit-Tests (Unity, ASAN/UBSAN)** für jede Schicht und jede öffentliche Funktion:
  - **Frame/CRC**: Golden Vectors bitgleich zu ST `SetUpSPIData` und `L9963Frame`; Bit-Flip-Erkennung; alle Feldgrenzen.
  - **Registermap**: YAML ↔ Header ↔ Abgleich mit ST/Squadra; RO-Felder sind nicht beschreibbar; Defaults stimmen.
  - **Timing**: DS-Rechenbeispiel (38,25 µs / 282 µs, ×1,5 → 60 / 425 µs); Overrides; Frequenzwechsel-Regel.
  - **Config**: jedes Feld mit Grenzwerten, `validate` mit allen Fehlerfällen, `apply` erzeugt genau die erwarteten Registerwerte (Broadcast vs. pro Device).
  - **Umrechnung**: jede Rohwert↔physikalisch-Funktion gegen DS-Tabellen, inklusive Rundung und Vorzeichen (Coulomb Counter).
- **Simulator-Tests** (Chain + L9963T-Modell) für **jede Feature-Funktion**:
  - Erwarteter Frame-Verkehr und erwartete Registerwirkung.
  - Link: Für alle 3 Strategien:
    - kein Frame unter dem Inter-Frame-Minimum,
    - n Reads in n+1 Frames bzw. ohne Zusatzkommandos,
    - letzter Burst-MOSI ist ein gültiges Kommando,
    - Queue-Grenzen des L9963T (3/20).
  - Fehlerinjektion: CRC, falsches Echo, GSW, Timeout, fehlender Burst-Frame, Comm-Timeout. Prüfen, dass Retry und Statusrückgabe korrekt sind.
  - Abläufe: Wakeup/Adressierung, Recovery nach MCU-Reset, ISO_FREQ-/Amplitudenwechsel ohne Frameverlust, Open-Wire- und Konvertierungs-State-Machines, Balancing-Zustände, Fault-Auswertung.
- **Python-Referenzmodell** (`test/py/`):
  - Eine **unabhängige** Implementierung von CRC6, Frame-Encode/Decode, Timing-Formel 20, Registerfeld-Packing (aus dem YAML) und allen Umrechnungen, direkt nach Datenblatt.
  - pytest + **Hypothesis** (property-based) vergleichen sie über cffi mit der C-Library, mit Tausenden Zufallseingaben je Lauf.
  - Gleichzeitig erzeugt das Modell die Golden Vectors für die Unity-Tests.
  - Invarianten, z. B.: `decode(encode(x)) == x`; jeder 1-Bit-Fehler wird erkannt; Umrechnungen sind monoton.
- **Fuzzing** (`test/fuzz/`, libFuzzer, alternativ AFL++):
  - Zufällige oder kaputte MISO-Ströme durch Frame-Parser, Link-Layer (alle 3 Strategien), Burst-Decoder und `config_validate`.
  - Anforderung: niemals Absturz, Hänger oder Out-of-Bounds, immer ein definierter Status.
  - Kurzlauf in jeder CI, Langlauf nightly; Crash-Inputs wandern als Regressionstests in die Suite.
- **Trace Record & Replay** (`test/traces/`):
  - Der Port bekommt einen optionalen Recorder (Decorator um `spi_xfer`/Pins/Zeit), der den kompletten Verkehr auf echter Hardware in ein einfaches Textformat mitschneidet.
  - Ein Replay-Port spielt diese Mitschnitte auf dem Host ab. Die Library muss dieselben Frames senden und dieselben Ergebnisse liefern.
  - Echte HW-Daten (inkl. Störungen) werden so zu dauerhaften CI-Regressionstests.
  - Bis echte Traces vorliegen, werden Traces aus dem Simulator erzeugt.
- **Statische Analyse**: **MISRA C:2012** (cppcheck-MISRA-Addon in der CI, optional PC-lint wie im AMS-Ordner `pclint/`), dazu clang-tidy und cppcheck. Abweichungen werden begründet dokumentiert (Deviation-Liste).
- **Mutation Testing** (mull): Läuft nightly bzw. vor Releases. Überlebende Mutanten zeigen Testlücken. Ziel: Mutation-Score ≥ 80 % für frame/link/reg/config.
- **Coverage-Ziel**: ≥ 90 % Zeilen gesamt, 100 % für frame/timing/link/reg/config (gcov/gcovr, Report als CI-Artefakt).
- **CI-Stufen**: jeder Push = Build-Matrix + Unit + Sim + Python + Kurz-Fuzz + MISRA + Coverage; nightly = Lang-Fuzz + Mutation.

**AMS-Integration (separat, im AMS-Repo):** Die bestehende GoogleTest-Suite (`./make` bzw. Docker) läuft in beiden Varianten (Fake sowie Library + Simulator) plus Build mit `-std=gnu++11`. Sie testet nur die AMS-Seite (Fassade, Port, Config), nicht die Library selbst.

### Hardware-Tests (jede Funktion, Umfang richtet sich nach verfügbarer Hardware)

Welche Hardware bereitsteht, klärt sich später. Der Plan legt deshalb nur das **Vorgehen** fest, keinen festen Aufbau:

- **Jede öffentliche Funktion** bekommt einen HW-Testfall.
  - **HIL über Unity**: Die Unity-Tests aus `test/hil/` werden mit einem echten Port für das jeweilige Target gebaut (SPC5, STM32 o. a.) und geben die Ergebnisse über Serial aus. Es sind dieselben Testfälle wie auf dem Host, nur gegen echte Chips.
  - Interaktive Testfälle warten auf eine Bestätigung über Serial.
  - Jeder HIL-Lauf schneidet gleichzeitig einen Trace für das Replay mit.
- **Gegenlesen**: Jeder schreibende Zugriff wird per Readback und unabhängigem Register-Dump verifiziert. Messwerte werden mit der bisherigen ST-Implementierung (Feature-Flag) und, wo möglich, mit einer externen Referenzmessung verglichen.
- **Optische/manuelle Tests**, wo die Software allein nichts beweist (z. B. Balancing-LEDs/-Strom, Fault-Line, GPIO-Ausgänge, Sleep/Wakeup, Signalverlauf auf dem Oszilloskop): Ich beschreibe, was zu tun ist und was zu sehen sein sollte; du meldest, was du siehst. Das Ergebnis wird in der Testmatrix festgehalten.
- Gefundene Abweichungen werden zuerst als SW-Testfall im Simulator nachgestellt und erst dann behoben.
