# Hardware i zachowanie `firmware/zephyr-template`

Ten projekt jest przeznaczony wyłącznie dla płytki pilota nRF52832 opisanej
przez `zephyr/app.overlay`. Nie reprezentuje ogólnej płytki nRF52 DK.

Format BLE opisany w tym dokumencie jest prototypem stanowiska testowego.
Nie utrzymuje kompatybilności wstecznej ze starszymi ramkami pilotowego
firmware i może zostać zmieniony wraz z kolejnymi iteracjami detekcji zdarzeń.

## Przypisanie pinów

| GPIO | Element | Zachowanie firmware |
|---|---|---|
| P0.03 | INT1 LIS2DH | wejście zdarzenia ruchu; edge to active |
| P0.05 | PWM0 OUT0 | jedna połowa buzzer różnicowego |
| P0.06 | PWM0 OUT1 | odwrócona druga połowa buzzer różnicowego |
| P0.07 | LIS2DH CS | wyjście; inicjalizacja ustawiona na stan wysoki |
| P0.08 | LIS2DH SDO/SA0 | nie jest konfigurowany jako GPIO |
| P0.11 | I2C0 SDA | LIS2DH, adres 0x19 |
| P0.12 | I2C0 SCL | LIS2DH, adres 0x19 |
| P0.13 | przycisk `+` / sw0 | podciąganie, aktywny stan niski logiczny |
| P0.14 | przycisk `-` / sw1 | podciąganie, aktywny stan niski logiczny |
| P0.17 | RGB red | `GPIO_ACTIVE_LOW` |
| P0.18 | RGB green | `GPIO_ACTIVE_LOW` |
| P0.19 | RGB blue | `GPIO_ACTIVE_LOW` |

P0.07 jest ustawiany na wysoki przed odczytem czujnika. P0.08 pozostaje
wyprowadzeniem SDO/SA0 sterowanym przez układ płytki i nie jest używane jako
wyjście nRF52832.

P0.03/INT1 jest wejściem zdarzenia LIS2DH bez podciągania ani ściągania w DTS.
INT1 LIS2DH działa w push-pull, więc nie są wymagane ani `GPIO_PULL_UP`,
ani `GPIO_PULL_DOWN`; dodawanie podciągania zwiększałoby pobór prądu.

## Przycisk i BTHome

Oba przyciski są konfigurowane z `gpio_dt_spec.dt_flags` i reagują na obie
krawędzie. Po 50 ms debounce pracują jako maszyna stanów:

- pierwszy klik czeka 280 ms na drugi klik,
- przytrzymanie powyżej 700 ms generuje zdarzenie long,
- po przytrzymaniu puszczenie przycisku nie generuje dodatkowego kliknięcia.

Po zdarzeniu firmware zatrzymuje poprzednią reklamę i nadaje tę samą ramkę
cztery razy co 35 ms, a potem zatrzymuje radio:

```text
AD flags:
0x01, 0x06

BTHome v2 service data:
0x16, 0xD2, 0xFC,
0x40,
0x00, packet_id,
0x3A, plus_event_or_none,
0x3A, minus_event_or_none
```

W polu `BT_DATA_SVC_DATA16` nadawane jest dziewięć bajtów po identyfikatorze
typu: `D2 FC 40 00 packet_id 3A plus_event 3A minus_event`. Nie występują
dodatkowe bajty zerowe po obiekcie przycisku.

`event` ma standardowe wartości BTHome: `0x01` press, `0x02` double press i
`0x04` long press. Pierwszy obiekt `0x3A` reprezentuje przycisk `+`,
drugi przycisk `-`; nieaktywny przycisk ma wartość `0x00` (`None`).
Dodatkowe manufacturer data także rozróżnia przycisk:

```text
type=0xFF
0xFF, 0xFF, 'P', 'L', 'T', '1', '+' lub '-', event
```

Manufacturer ID `0xFFFF` jest użyty jako lokalny, własny identyfikator
rozszerzenia; główną encję BTHome nadal tworzą pola `0xD2FC` i `0x3A`.
Pole `0x00` jest 8-bitowym `packet_id`: jeden numer jest zwiększany przy
każdym nowym zdarzeniu przycisku i identyczny we wszystkich ramkach jednego
burstu. Reklama używa identyczności `BT_LE_ADV_OPT_USE_IDENTITY`, a prywatność
adresu jest wyłączona w `prj.conf`, dzięki czemu tożsamość BLE pozostaje stała.

Pakiety są budowane wyłącznie przez `ble_bthome.c`. Moduły przycisków i ruchu
wywołują funkcje domenowe z `ble_bthome.h`; nie składają ręcznie bajtów
`0xD2FC` ani `PLT1`.

`packet_id` jest wspólny dla przycisków i wszystkich przyszłych zdarzeń
akcelerometru. Każdy nowy burst zwiększa numer raz, a wszystkie jego cztery
reklamy otrzymują ten sam numer. Burst ma priorytet nad pasywym skanowaniem:
nowe zdarzenie zatrzymuje aktywne skanowanie i poprzednią reklamę, następnie
nadaje cztery ramki co 35 ms. Skanowanie nie rozpoczyna się ponownie przed
zakończeniem burstu.

## Status z Home Assistant

Co 5 minut firmware uruchamia pasywne okno skanowania przez 200 ms. Gdy wykryje
swoją ramkę manufacturer data, waliduje i enqueuje status:

```text
0xFF, 0xFF, 'P', 'L', 'T', '1',
prio, rgb_mask, blinks,
beep_freq_le, beep_freq_hi,
beep_ms_le, beep_ms_hi
```

- `prio`: 0 low, 1 normal, 2 high,
- `rgb_mask`: bit 0 red, bit 1 green, bit 2 blue,
- `blinks`: 1–8,
- `beep_freq_hz`: 1–5000 Hz,
- `beep_ms`: 1–500 ms.

Ramka statusowa traktuje `blinks == 0` i `beep_ms == 0` jako nieprawidłowe.
Nie ma ramkowego trybu „bez mignięć jako samego beep” ani „bez beep”
przez wartość 0: odpowiednio `blinks` musi wynosić 1–8, a `beep_ms`
1–500. Lokalny bezbeepowy status może mieć `beep_freq_hz == 0`;
`beep_ms == 0` jest wtedy wyłącznie wartością pomocniczą lokalnego
`status_cmd`, a nie polem wolnej ramki BLE.

Statusy normalnego i niższego priorytetu trafiają do kolejki ośmiu pozycji.
Status wysoki może natychmiast zastąpić aktywną sygnalizację. Diody i PWM są
wyłączane po każdym impulsie. Układ nie utrzymuje ciągłego RX ani połączenia.
Dołączone ramki statusowe przechodzą przez osobny bufor wejściowy ośmiu pozycji,
dzięki czemu kilka ramek w jednym oknie skanowania nie nadpisuje się wzajemnie.
Po zakończeniu ostatniego impulsu LED i PWM pozostają wyłączone; kolejny krok
worka jest planowany tylko przy przerwie między impulsami albo kolejnym statusie.
Burst reklamowy przycisków i ruchu oraz okna skanowania współdzielą stan radia:
burst reklamowy nigdy nie uruchamia się równocześnie ze skanowaniem, a
planowane okno skanowania nie startuje, dopóki aktywny jest burst.
Każdy burst zatrzymuje poprzednią reklamę i zatrzymuje aktywne skanowanie przed
nadawaniem czterech ramek co 35 ms.
Jeżeli planowe okno skanowania trafia na aktywny burst, jest ponawiane po 200 ms
zamiast przesuwać kolejny cykl o pełne 5 minut. Po udanym starcie lub innym
błędzie okresowe planowanie wraca do pełnego interwału 5 minut.
Gdy ruch wywołuje `ble_bthome_start_status_scan_from_motion()`, a okno
`scan_window_work` już trwa, funkcja przedłuża `scan_stop_work` o kolejne 200 ms.
Nie zmienia harmonogramu następnego, okresowego okna 5-minutowego.

## LIS2DH i ruch

I2C0 działa ze 100 kHz. Firmware rejestruje czujnik pod `0x19` i nie steruje
P0.08/SA0. Rejestry aktywowane przy starcie:

- `CTRL_REG1 (0x20)`: tryb 100 Hz, low-power, X/Y/Z,
- `CTRL_REG4 (0x23)`: zakres 2 g i aktualizacja rejestrów,
- `CTRL_REG3 (0x22)`: sygnał INT1,
- `INT1_CFG (0x30)`: zdarzenie na X/Y/Z,
- `INT1_THS (0x32)`: próg ruchu `0x18`,
- `INT1_DURATION (0x33)`: minimalny czas zdarzenia `0x02`,
- `CTRL_REG5 (0x24)`: latch INT1.
- `CTRL_REG2 (0x21)`: normalny tryb filtru górnoprzepustowego i HPF dla AOI1.

INT1/P0.03 przekazuje zdarzenie do opóźnianego worka. Firmware nie odpytywa
LIS2DH cyklicznie przez I2C; konfigurację rejestrów kończy odczyt rejestru HP
i wyczyszczenie `INT1_SRC` przed uzbrojeniem pinu P0.03.

Przy każdym wykrytym ruchu:

- firmware odczytuje `INT1_SRC`,
- wysyła burst reklamowy BTHome `0x21, 0x01`,
- wysyła `PLT1` z `'M', 1`,
- uruchamia lokalny status LED `PRIO_LOW`.

Oddzielnie pasywne okno skanowania statusu trwa 200 ms i uruchamia się z ruchu
dopiero po upływie cooldownu 60 s (`MOTION_SCAN_COOLDOWN_MS`). Kolejne zdarzenia
ruchu w trakcie tego cooldownu nie uruchamiają nowego okna RX. Burst reklamowy
i lokalna sygnalizacja LED działają przy każdym ruchu, niezależnie od cooldownu.

## Ramki zdarzeń LIS2DH

Podstawowe zdarzenie ruchu jest już podłączone do `ble_bthome.c`:

```text
BTHome advertisement data:
0x16, 0xD2, 0xFC,
0x40, 0x00, packet_id, 0x21, 0x01

BT_DATA_SVC_DATA16 payload:
7 bajtów: 0xD2, 0xFC, 0x40, 0x00, packet_id, 0x21, 0x01
PLT1:
0xFF, 0xFF, 'P', 'L', 'T', '1', 'M', motion_event
```

Obiekt `0x21` to binarny motion BTHome, a wartość `0x01` oznacza ruch.
Kontrakt PLT1 przechowuje identyczne zdarzenie w polu ostatnim; obecnie
`MOTION_EVT_MOVE = 1`.

## Checklisty przed testami na stanowisku

- [ ] W eterze BLE (nRF Connect lub sniffer) sprawdzić ramki BTHome `0xD2FC`
  oraz `PLT1` `0xFFFF` dla przycisków `+` i `-`: single, double i long.
- [ ] Sprawdzić ruch: BTHome `0x21, 0x01` oraz `PLT1` `'M', 1`.
- [ ] Sprawdzić cztery pakiety każdego burstu co 35 ms i inkrementację
  `packet_id` między kolejnymi burstami.
- [ ] Przy wielokrotnym ruchu przed upływem 60 s sprawdzić w logach RTT, że
  burst BTHome i lokalna sygnalizacja LED działają za każdym razem, natomiast
  nowe okno RX skanowania nie uruchamia się ponownie.
- [ ] Podczas aktywnego okna skanowania 200 ms nacisnąć przycisk lub wygenerować
  ruch i upewnić się, że skanowanie zostaje przerwane bez błędów stosu BLE
  w logach RTT.
