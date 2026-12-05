# Sprzęt i zachowanie `firmware/zephyr-template`

Projekt jest przeznaczony dla płytki pilota z nRF52832, a nie dla ogólnej
płytki nRF52 DK. `nrf52_dk` w PlatformIO jest profilem kompilacji; mapowanie
sprzętu pilota znajduje się w [overlayu](../zephyr/app.overlay).

Profil `nrf52_dk_bench` dziedziczy kompilację `nrf52_dk`, ale przy stanowiskowych
testach skraca cooldown ruchu do 5 s i wydłuża okno skanowania PLT1 do 2 s
przez `STATUS_SCAN_MS=2000U` oraz `MOTION_SCAN_COOLDOWN_MS=5000LL`.

## Wersje sprzętu, SDK i kompatybilność

- **SoC:** Nordic nRF52832.
- **Rewizja PCB:** nieznana; repozytorium nie podaje numeru rewizji.
- **Zasilanie:** płytka ma koszyk CR2450 (nominalnie 3 V, według
  [głównego README](../../../README.md)). Złącze SWD może podać 3,3 V na VDD
  tylko wtedy, gdy płytka nie ma własnego zasilania; nie jest to jej nominalne
  napięcie robocze.
- **Środowisko:** Zephyr 4.4.2 i PlatformIO `nordicnrf52` 11.0.0. To wersje
  odczytane z aktualnego builda i lokalnej instalacji; `platformio.ini` nie
  przypina wersji platformy, więc nie są gwarancją identycznego środowiska
  przy kolejnym buildzie. Pakiet PlatformIO `framework-zephyr` ma wersję
  `3.40402.0`.
- **CMake:** minimum 3.20.0, zgodnie z `zephyr/CMakeLists.txt`.
- **Konfiguracja:** `CONFIG_BT=y`, `CONFIG_BT_BROADCASTER=y`,
  `CONFIG_BT_OBSERVER=y`, `CONFIG_BT_PRIVACY=n`, `CONFIG_PM=y`,
  `CONFIG_PM_DEVICE=y`, `CONFIG_USE_SEGGER_RTT=y`,
  `CONFIG_NRF_APPROTECT_USE_UICR=y` i `CONFIG_NRF_APPROTECT_LOCK=n`
  ([`prj.conf`](../zephyr/prj.conf)).
- **Logi i pliki:** logi korzystają z SEGGER RTT, a `uart0` jest wyłączony
  w overlayu. Skrypt [`post_build_bin.py`](../post_build_bin.py) generuje
  `.pio/build/nrf52_dk/zephyr/zephyr.bin` z `firmware.elf` po utworzeniu HEX.
- **Ograniczenia:** inny SoC wymaga dostosowania overlayu i konfiguracji.
  Ramki BTHome i własne rozszerzenie `PLT1` są prototypowe i mogą zmieniać
  się między iteracjami.

## Piny pilota

| Pin nRF52832 | Funkcja |
|---|---|
| P0.03 | LIS2DH INT1, wejście zdarzenia ruchu |
| P0.05, P0.06 | PWM0, różnicowe wyjście buzzera |
| P0.07 | LIS2DH CS, ustawiany wysoko |
| P0.08 | LIS2DH SDO/SA0; nie jest sterowany jako GPIO |
| P0.11, P0.12 | LIS2DH SDA/SCL, I2C0, adres `0x19` |
| P0.13, P0.14 | Przyciski `+` i `-`, aktywne niskim poziomem |
| P0.17–P0.19 | RGB: czerwony, zielony, niebieski; wyjścia aktywne niskim poziomem |

INT1 jest wyjściem push-pull, więc P0.03 nie ma w overlayu podciągania.
Szczegóły pinów i konfiguracji urządzeń są w [overlayu](../zephyr/app.overlay).

## Przyciski, BLE i statusy

Przyciski mają debounce 50 ms, okno dwukliku 280 ms i próg długiego
przytrzymania 700 ms. Zdarzenie generuje cztery identyczne reklamy co 35 ms;
między burstami zwiększany jest wspólny dla przycisków i ruchu `packet_id`.

Reklama zawiera dane BTHome v2:

```text
przycisk: D2 FC 40 00 packet_id 3A plus_event 3A minus_event
ruch:     D2 FC 40 00 packet_id 21 01
```

Wartości zdarzeń przycisku to `0x01` (klik), `0x02` (dwuklik) i `0x04`
(długie przytrzymanie); nieaktywny przycisk ma `0x00`. Dodatkowe dane
manufacturer data `PLT1` rozróżniają przycisk i niosą zdarzenia ruchu
(`'M', 1`). Adres BLE pozostaje stały, bo prywatność jest wyłączona.

Co 5 minut urządzenie skanuje pasywnie przez 200 ms w poszukiwaniu statusu
Home Assistant. Wszystkie operacje start/stop skanowania i reklamowania oraz
stan radia są serializowane jednym mutexem; burst zatrzymuje skanowanie przed
rozpoczęciem reklam. Ramka manufacturer data musi mieć identyfikator `0xFFFF`,
sygnaturę `PLT1` i co najmniej 13 bajtów. Dekoder sprawdza priorytet, maskę RGB,
liczbę błysków, częstotliwość i czas buzzera; akceptowane zakresy to błyski
1–8, częstotliwość 1–5000 Hz i czas 1–500 ms. Dodatkowe bajty po polach statusu
są ignorowane dla rozszerzalności.

Statusy trafiają do kolejki FIFO ośmiu pozycji. Komenda o ściśle wyższym
priorytecie przerywa aktywny status; status o równym lub niższym priorytecie
czeka w kolejce. Komenda bez dźwięku nie zmienia PWM, chyba że przerywa aktywny
status z trwającym tonem. Błąd startu reklamy kończy bieżący burst, zeruje jego
licznik pakietów i planuje ponowienie skanowania po 200 ms. Nieudane
zatrzymanie radia podczas burstu (`bthome_burst_handler` i
`bthome_burst_stop_handler`) jest ponawiane co 15 ms, maksymalnie pięć razy;
zamykanie okna przez `scan_stop_handler` ponawia się co 200 ms, również
maksymalnie pięć razy. Po wyczerpaniu limitu firmware loguje błąd i czyści
wewnętrzne flagi aktywności, ale zachowuje informację, że stan kontrolera jest
niepewny. Następna operacja startu najpierw próbuje uzgodnić radio przez API
stop albo przyjmuje `-EALREADY`; nie ma nieograniczonej pętli work. Po
próbie startu reklamy następne skanowanie następuje po 200 ms
(`STATUS_SCAN_RETRY_MS`). Powrót do zwykłego harmonogramu
`STATUS_SCAN_INTERVAL` (5 minut) dotyczy rezygnacji po wyczerpaniu limitu prób
zatrzymania radia w `abandon_burst_locked()`. Po wyczerpaniu prób zamknięcia
okna kolejna próba nastąpi przy następnym oknie okresowym lub żądaniu
skanowania wywołanym ruchem. Jeśli żądanie skanowania wywołane ruchem trafi
w aktywny burst BLE, czyli `start_status_scan_locked()` zwróci `-EBUSY`,
firmware ponawia uruchomienie okna po 200 ms (`STATUS_SCAN_RETRY_MS`),
maksymalnie przez 10 prób.

Okno rozpoczęte okresowo trwa 200 ms. Jeśli skanowanie jest już aktywne i ma
zaplanowane zatrzymanie, obsługa okresowa nie przesuwa jego terminu; gdy terminu
brak (także po przyjęciu `-EALREADY`), ustawia 200 ms. Żądanie wywołane ruchem
zawsze ustawia termin 200 ms od tego żądania, również gdy rozszerza już aktywne
okno.

CS LIS2DH na P0.07 jest ustawiany wysoko w `board_early_init` przed inicjalizacją
czujnika. Firmware konfiguruje rejestry ruchu przez I2C, odczytuje rejestr
`0x26`, czyści zatrzask `INT1` odczytem `INT1_SRC (0x31)`, a dopiero potem
konfiguruje i uzbraja GPIO P0.03. Obsługa każdego przerwania ponownie odczytuje
`INT1_SRC`; błędy I2C są ponawiane po 100 ms, a nadal aktywna linia INT1 po
10 ms. Jeśli nie można odczytać stanu GPIO, zdarzenie diagnostyczne jest
logowane i sprawdzenie ponawiane po 100 ms. To opis zachowania firmware, nie
potwierdzenie pomiarami na płytce.

Ruch nadaje własne zdarzenie BTHome i uruchamia lokalny status LED bez dźwięku;
skanowanie wywołane ruchem podlega cooldownowi 60 s.

## LIS2DH i weryfikacja

LIS2DH działa przez I2C0 100 kHz pod adresem `0x19`. Firmware konfiguruje
czujnik przy starcie i reaguje na INT1/P0.03; nie odpytuje go cyklicznie.
Obsługiwane zdarzenie ruchu wysyła BTHome `0x21, 0x01` i `PLT1` `'M', 1`.
Inicjalizacja przerwania jest warunkowana powodzeniem konfiguracji rejestrów i
wyczyszczenia zatrzasku. Błąd zatrzymuje uzbrajanie INT1, zamiast pozostawiać
czujnik w nieokreślonym stanie.

Po obsłużeniu zdarzenia firmware ponownie sprawdza P0.03. Utrzymujący się stan
wysoki lub błąd odczytu INT1 jest ponawiany najwyżej osiem razy: co 10 ms dla
aktywnej linii i co 100 ms dla błędu odczytu GPIO/I2C. Nowe zbocze INT1
natychmiast anuluje opóźnioną próbę i restartuje liczbę ponowień. Po osiągnięciu
limitu firmware loguje `LIS2DH INT1 retry limit reached: 8/8` i nie wywołuje
dodatkowego `k_work_reschedule()` do następnego zbocza INT1; licznik jest też
zerowany po odczytaniu nieaktywnej linii.

Przed uznaniem zachowania za zweryfikowane na sprzęcie sprawdź:

- reklamy BTHome i `PLT1` dla kliknięcia, dwukliku, długiego przytrzymania
  oraz ruchu; potwierdź cztery pakiety w każdym burście i zmianę `packet_id`;
- przerwanie skanowania BLE przez zdarzenie przycisku lub ruchu bez błędów
  stosu w logach RTT;
- przy kolejnych ruchach w okresie cooldownu: burst i lokalny LED przy każdym
  zdarzeniu, ale bez ponownego okna skanowania.
