# Hardware i zachowanie `firmware/zephyr-template`

Ten projekt jest przeznaczony wyłącznie dla płytki pilota nRF52832 opisanej
przez `zephyr/app.overlay`. Nie reprezentuje ogólnej płytki nRF52 DK.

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
| P0.13 | przycisk `+` / sw0 | podciąganie, aktywny stan niskich logiczny |
| P0.14 | przycisk `-` / sw1 | podciąganie, aktywny stan niskich logiczny |
| P0.17 | RGB red | `GPIO_ACTIVE_LOW` |
| P0.18 | RGB green | `GPIO_ACTIVE_LOW` |
| P0.19 | RGB blue | `GPIO_ACTIVE_LOW` |

P0.07 jest ustawiany na wysoki przed odczytem czujnika. P0.08 pozostaje
wyprowadzeniem SDO/SA0 sterowanym przez układ płytki i nie jest używane jako
wyjście nRF52832.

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
0x3A, event
```

`event` ma standardowe wartości BTHome: `0x01` press, `0x02` double press i
`0x04` long press. Dodatkowe manufacturer data rozróżnia przycisk:

```text
type=0xFF
0xFF, 0xFF, 'P', 'L', 'T', '1', '+' lub '-', event
```

Manufacturer ID `0xFFFF` jest użyty jako lokalny, własny identyfikator
rozszerzenia; główną encję BTHome nadal tworzą pola `0xD2FC` i `0x3A`.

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

Statusy normalnego i niższego priorytetu trafiają do kolejki ośmiu pozycji.
Status wysoki może natychmiast zastąpić aktywną sygnalizację. Diody i PWM są
wyłączane po każdym impulsie. Układ nie utrzymuje ciągłego RX ani połączenia.
Dołączone ramki statusowe przechodzą przez osobny bufor wejściowy ośmiu pozycji,
dzięki czemu kilka ramkach w jednym oknie skanowania nie nadpisuje się wzajemnie.
Po zakończeniu ostatniego impulsu LED i PWM pozostają wyłączone; kolejny krok
worka jest planowany tylko przy przerwie między impulsami albo kolejnym statusie.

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

INT1/P0.03 przekazuje zdarzenie do opóźnianego worka. Firmware odczytuje
`INT1_SRC`, sygnalizuje ruch i uruchamia krótkie okno sprawdzenia statusu.
Firmware nie odpytywa LIS2DH cyklicznie przez I2C. Skonfigurowanie rejestrów
jest zakończone odczytem rejestru HP i wyczyszczeniem `INT1_SRC` przed
uzbrojeniem pinu P0.03. Okna skanowania wywołane ruchem mają cooldown 60 s;
przerwanie i sygnalizacja lokalna mogą pozostać aktywne, ale RX nie jest
uruchamiany przy każdym zdarzeniu.
