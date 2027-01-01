<p align="center"><img src="docs/img/icon.png" width="128" alt="Icona di Toolbox"></p>

# Toolbox

[English](README.md)

Test rapidi dell'hardware e un modo per cambiare la board o lo schermo della tua console **senza portare la scheda SD al computer**. Per la R36S con [ZyperOS](https://zyperos.com) o dArkOS / dArkOSen.

La finestra ha lo stesso aspetto di ZyperOS: segue l'accent, il tema chiaro/scuro, il tono dello sfondo e gli angoli che hai scelto.

<p align="center">
  <img src="docs/img/shelf-dark.png" width="48%" alt="Toolbox nello scaffale Ports (scuro)">
  <img src="docs/img/shelf-light.png" width="48%" alt="Toolbox nello scaffale Ports (chiaro)">
</p>

## Cosa fa

| | |
|---|---|
| **LED** | Trova la luce e prova rosso, blu o entrambi. Alla fine il controllo torna al sistema. Il colore della tua luce (verde o blu) si salva, cosi' *LED Lights > Color* di ZyperOS lo mostra giusto. |
| **Audio test** | Toni morbidi a sinistra, a destra, su entrambi gli altoparlanti, e una scala di frequenze. Volume basso, senza stressare le casse. |
| **Screen test** | Tinte unite, sfumatura, barre colorate, griglia e scacchiera a un pixel. Possono cambiare da sole, in ordine o a caso (X), ogni 0,5, 1, 2, 5, 15 o 30 secondi (Su/Giù). |
| **Buttons test** | Croce, A/B/X/Y, spalle, FN, Select/Start e i due stick con i loro valori. Tieni premuto B per uscire. |
| **Benchmark** | Prove rapida, standard ed estesa di CPU, memoria e grafica, un Game test, grafici delle temperature e lo storico dei risultati. |
| **Sensors** | Temperature e velocità dal vivo, con un registro che puoi lasciare attivo. |
| **Wi-Fi** | Chip, driver e rete, scansione, passaggio alla rete conosciuta più forte e un controllo che ricollega. |
| **Frequencies** | Velocità attuale di CPU, GPU e RAM (con A ognuna è spiegata) e il servizio Turbo boost. |
| **Overclock** | Velocità oltre quelle di serie, applicate solo con **Apply** dopo un avviso. Solo per console con un dissipatore aggiunto. Cosa c'è dipende dal sistema e dalla console. |
| **Change panel / board** | Elenca gli schermi e le board che le tue impostazioni di avvio possono usare (R36S V21 e V30/V22, R36XX, motore, RGB20S, R46H e i cloni). Le scelte che non corrispondono alla tua console sono in grigio. |
| **Bluetooth** | Installa un driver Bluetooth per il chip USB (Realtek RTL8723BU), collega una cuffia e ne imposta la qualita' del suono (SBC, AAC, LDAC se la cuffia lo supporta). I tasti volume comandano la cuffia, anche dentro i port. |
| **Battery** | Carica, stato, tensione, corrente e potenza, un grafico di tensione o carica (1 ora, 12 ore, 24 ore o dall'ultima carica completa; i buchi in cui la console era spenta sono tratteggiati) e un interruttore che registra la batteria ogni minuto anche a Toolbox chiusa (lo stesso registro di Pulso 36; il CSV non viene mai cancellato). |
| **Autostart** | Cosa parte con la console: gli script di avvio, l'avvio del Bluetooth, `launch.sh`. Puo' ripararli e rimettere l'ultima copia che funzionava (sempre con una copia di sicurezza prima). |
| **Services** | Cosa sta girando ora, con un pallino verde o rosso: Bluetooth audio, Battery log e i servizi nativi di ZyperOS (Wi-Fi, watchdog, cambio cuffie, memoria compressa). Tieni premuto A per riavviare i nostri. |
| **About** | Autore, versione e stile dell'icona nello scaffale (cartone, grigia o accent). Tieni premuto X per un **Device report**: un file di testo in `toolbox/report/` con modello, kernel, schermo, chip Wi-Fi e Bluetooth e altro, senza password, nomi Wi-Fi, indirizzi MAC/IP o numeri di serie, da mandare a chi ti aiuta con una console che non conosce. Non viene inviato niente da solo. |

<p align="center">
  <img src="docs/img/battery.png" width="48%" alt="Battery">
  <img src="docs/img/battery-graph.png" width="48%" alt="Battery graph">
  <img src="docs/img/services.png" width="48%" alt="Services">
  <img src="docs/img/autostart.png" width="48%" alt="Autostart">
  <img src="docs/img/bluetooth.png" width="48%" alt="Bluetooth">
  <img src="docs/img/battery-log.png" width="48%" alt="Turning the battery log on">
</p>

<p align="center">
  <img src="docs/img/menu.png" width="48%" alt="Menu">
  <img src="docs/img/led.png" width="48%" alt="LED">
  <img src="docs/img/buttons.png" width="48%" alt="Buttons test (fatta sulla console)">
  <img src="docs/img/board.png" width="48%" alt="Change board">
</p>

Altre: [menu Test](docs/img/menu-test.png), [menu Hardware](docs/img/menu-hardware.png), [menu scuro](docs/img/menu-dark.png), [screen test](docs/img/screen.png), [audio test](docs/img/audio.png), [about](docs/img/about.png).

## Cambiare board o schermo

Toolbox modifica solo le righe `zy_*` di `r36s-boot.txt` nella partizione di boot.

- Per le scelte che corrispondono alla tua console chiede una semplice conferma.
- Una scelta in grigio puo' impedire l'avvio della console: per confermarla devi tenere premuto A per 3 secondi. Fallo solo se stai cambiando un pezzo, o spostando la scheda su un altro dispositivo.
- Accanto al file resta una copia dell'originale: `r36s-boot.txt.toolbox-orig` (la prima volta) e `r36s-boot.txt.toolbox-prev` (prima di ogni cambio). Per tornare indietro rimetti uno dei due come `r36s-boot.txt`.
- La partizione di boot si apre in scrittura solo per il cambio, si controlla il risultato e si rimette in sola lettura.
- Riavvia la console per applicare il cambio.

## Installazione

**Dallo R36S Store** (consigliato): apri lo store sulla console e installa *Toolbox*.

**A mano:** scarica `toolbox-1.5.0.zip` dalla [release](https://github.com/JostenSyon/toolbox/releases/tag/v1.5.0). Su ZyperOS scompattalo in `Roms/Ports` sulla SD (ottieni `Toolbox.sh` e la cartella `toolbox`) e aggiorna la lista dei giochi.

Su dArkOS / dArkOSen scompattalo in `/roms/tools` e aprilo da **Options > Tools**.

Fatto e provato su una sola R36S, con ZyperOS e dArkOSen; altri dispositivi e sistemi non sono stati provati.

### Su dArkOS / dArkOSen

*Change panel*, *Change board* e *Autostart* non ci sono. Turbo boost, Wi-Fi roam e watch e i registri di sensori e batteria girano come servizi systemd. Overclock può aggiungere il gradino RAM 928 MHz: scrive il file della board sulla partizione di boot e ne tiene una copia (*Restore original*).

## Overclock: da leggere prima

Le velocità più alte chiedono un raffreddamento migliore di quello di serie, e non tutti i chip le reggono: la console può bloccarsi o non avviarsi. Lo usi a tuo rischio. Su ZyperOS la copia del file di avvio è `r36s-boot.txt.pre-oc`; su dArkOS è il `.dtb.bak` accanto al file della board, e `TOOLBOX-RESTORE.txt` sulla partizione di boot spiega come rimetterlo.

Le tue scelte (colori del LED, stile dell'icona) stanno in `toolbox/toolbox.cfg`.

## Compilare

```bash
./build.sh
```

Compila il programma in Docker per la console (aarch64) e scrive `dist/toolbox-<versione>.zip`. Servono Docker e python3. Con gli stessi sorgenti lo zip e' sempre identico.

Per provare la finestra sul computer (servono SDL2 e SDL2_ttf):

```bash
cc -O2 $(sdl2-config --cflags) -Isrc src/toolbox_ui.c -o /tmp/toolbox $(sdl2-config --libs) -lSDL2_ttf -lm
TOOLBOX_FONTS=$HOME/fonts TOOLBOX_PAGE=menu TOOLBOX_SHOT=/tmp/menu.bmp /tmp/toolbox
```

I font sono quelli di ZyperOS, che non stanno in questo repository: metti `title.ttf` e `menu.ttf` (Lexend SemiBold e Regular) nella cartella indicata da `TOOLBOX_FONTS`.

`TOOLBOX_PAGE` puo' essere `menu`, `buttons`, `screen`, `ledcolor`, `board`, `dtb`, `audio` o `about`; con `TOOLBOX_BOOT=<cartella con r36s-boot.txt e overlays/>` e `TOOLBOX_SYSROOT=<finto /sys>` provi i cambi su delle copie. Usa una copia di `r36s-boot.txt`, mai la scheda vera.

## Cartelle

- `src/` il programma (SDL2, C): `toolbox_ui.c`, le icone incluse, `pad.h` (legge i tasti senza PortMaster)
- `package/` quello che va sulla console: il launcher e i suoi script (`zy_look.py` legge il tema di ZyperOS)
- `docker/`, `compat/`, `build.sh`, `tools/make_zip.py` la compilazione
- `docs/img/` screenshot

## Codice di terzi

Il driver Bluetooth include BlueZ, bluealsa (con fdk-aac e LDAC) e un `portkeys` modificato di [ZyperOS](https://github.com/tarikbc/ZyperOS) (GPL-3.0). La modifica a `portkeys` e' `package/toolbox/bt/portkeys-zyperos-1.1.2.patch`, da applicare a ZyperOS 1.1.2; gli altri programmi sono i progetti originali, compilati per aarch64.

## Link

- Release: <https://github.com/JostenSyon/toolbox/releases/tag/v1.5.0>
- R36S Store: <https://github.com/JostenSyon/r36s-store>

## Licenza

MIT, vedi [LICENSE](LICENSE).
