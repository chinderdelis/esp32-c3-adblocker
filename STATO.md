# Stato del progetto

Fork di [9M2PJU/9M2PJU-ESP32-C3-AdBlocker](https://github.com/9M2PJU/9M2PJU-ESP32-C3-AdBlocker):
un DNS adblocker su ESP32-C3 SuperMini. Uso e installazione sono in `README.md`; qui ci sono
i dettagli tecnici delle differenze e il lavoro aperto.

- Repository: <https://github.com/chinderdelis/esp32-c3-adblocker>
- Web flasher: <https://c3-adblocker-flasher.pages.dev>
- Ultimo aggiornamento: 2026-12-21, versione 1.4.0.

## Obiettivi

1. Alla prima configurazione scegliere il WiFi da una lista e digitare solo la password.
2. Uso nella rete locale.
3. Usare il LED della scheda come indicatore di stato.
4. Liste di blocco scaricate e aggiornate dalla scheda, dalle fonti dei maintainer.

Vincolo: il repository non deve contenere né pubblicare liste di terzi.

## Hardware di riferimento

ESP32-C3 (rev v0.4, flash 4 MB), USB nativa. LED blu su GPIO8, attivo basso. Il tasto BOOT
(GPIO9) premuto subito dopo l'accensione cancella il WiFi salvato.

## Fatto

- **Portale WiFi** (`scanOptions`, `handleScan`, `portalPage`, `runCaptivePortal` in
  `src/main.cpp`): modalità `WIFI_AP_STA` per scansionare con l'AP attivo; `GET /scan`
  (`?start=1` avvia; 202 = in corso, 200 = elenco `<option>`); pulsante "Rescan networks";
  nome di rete scrivibile a mano per le reti nascoste.
- **LED di stato** (`ledBlink`, `ledFlash`, `ledTick`, `LedUpdating`): veloce = portale;
  lento = connessione al WiFi; lampo di 0,75 secondi = richiesta DNS; doppio = aggiornamento
  liste. Pin modificabile con `-DSTATUS_LED_PIN=<n>`. I LED RGB non sono pilotati.
- **Liste unite sulla scheda** (variante `c3-single`; `src/list_build.h`, `src/list_core.h`):
  - fonti di default (`DEFAULT_UPDATE_URL`): Hagezi Pro e StevenBlack porn (che include la
    lista base). Dalla dashboard si possono indicare fino a 8 URL separati da spazio; un solo
    URL che finisce in `.bin` è trattato come lista già compilata;
  - formati: hosts, un dominio per riga, Adblock `||dominio^`;
  - ogni dominio diventa un hash di 40 bit in 64 file temporanei, poi ordinati in RAM senza
    doppioni. Formato 2: hash, filtro Bloom, intestazione in coda. Il formato 1 resta
    leggibile;
  - quando: subito se non c'è una lista, poi ogni 168 ore di funzionamento continuo;
  - la lista vecchia è cancellata solo dopo che tutte le fonti hanno risposto. Durante
    l'operazione il DNS non risponde; se poi fallisce, la scheda inoltra senza bloccare e
    ritenta ogni 10 minuti;
  - HTTPS senza verifica del certificato.
- `tools/build_blocklist.py` interpreta le regole Adblock e scarta i sottodomini ridondanti.
- `tools/build_release.sh` produce `release/c3-adblocker-<versione>.bin` (immagine unica da
  scrivere a `0x0`) e `web-flasher/dist/`, entrambe escluse da git. Rifiuta di compilare se
  `src/secrets.h` è diverso dall'esempio.
- Rimossi dal progetto originale: liste e binari precompilati, pagina `docs/`, workflow di
  pubblicazione, pulsanti di donazione.

### Verificato

- Sulla scheda: installazione da zero con il web flasher in locale, configurazione WiFi,
  download e unione delle liste (405.308 righe, 350.830 domini, circa 6 minuti), blocco.
- Lampo per richiesta DNS e doppio lampeggio durante l'aggiornamento.
- Parser del firmware e `tools/build_blocklist.py` estraggono gli stessi domini; 37 test
  passano.

### Non ancora verificato

- Filtro Bloom: nelle prime prove non è stato creato per memoria insufficiente; ora è
  costruito a porzioni, da controllare (`"bloom"` in `/stats.json`). Senza filtro tutto
  funziona: circa 6 ms per i domini bloccati e 41 ms per quelli inoltrati.
- Aggiornamento settimanale automatico.
- Installazione dal sito del web flasher pubblicato.

## Da fare

1. Variante ESP32-C3 SuperMini con display OLED: supporto al display, poi binario nella
   release e nel flasher.
2. Variante `c3` (due slot applicazione): non pubblicata, scarica ancora la lista
   precompilata del progetto originale. Sistemarla o rimuoverla.
3. Facoltativi: allowlist, esportazione del log, telemetria MQTT.

## Compilare e pubblicare

```bash
cp src/secrets.example.h src/secrets.h   # una volta; i segnaposto restano così
pio run -e c3-single -t upload           # firmware; mantiene lista e configurazione
tools/build_release.sh                   # binario di release e cartella del flasher
npx wrangler pages deploy web-flasher/dist --project-name c3-adblocker-flasher
```

Cloudflare Pages usa il caricamento diretto: un `git push` non aggiorna il sito. La versione
di `espressif32` in `platformio.ini` è fissata: non aggiornarla senza controllare che il
firmware stia nella partizione.
