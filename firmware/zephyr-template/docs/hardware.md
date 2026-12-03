# Sprzęt projektu Zephyr Template

## Przeznaczenie

Projekt jest szablonem aplikacji Zephyr dla płytki pilota z nRF52832, a nie
neutralnym przykładem dla dowolnej płytki nRF52 DK. Overlay konfiguruje
peryferia tej płytki: akcelerometr LIS2DH, diodę RGB, przyciski i buzzer.
Źródłem konfiguracji jest `zephyr/app.overlay`.

Poniższe zestawienie opisuje konfigurację projektu oraz połączenia odnotowane
w głównym README. Nie zastępuje pomiarów na płytce.

## Przypisanie pinów nRF52832

| Pin fizyczny MCU | GPIO | Element / sygnał | Konfiguracja projektu |
|---|---|---|---|
| 5 | P0.03 | LIS2DH INT1 | Wejście przerwania, aktywne stanem wysokim |
| 6 | P0.04 | LIS2DH INT2 | Wejście przerwania, aktywne stanem wysokim |
| 7 | P0.05 | Buzzer, kanał PWM0 OUT0 | Wyjście PWM |
| 8 | P0.06 | Buzzer, kanał PWM0 OUT1 | Wyjście PWM z odwróconą polaryzacją |
| 9 | P0.07 | LIS2DH CS | Wyjście ustawiane na stan wysoki przed inicjalizacją |
| 10 | P0.08 | LIS2DH SDO/SA0 | Nie sterowane przez obecne firmware |
| 14 | P0.11 | LIS2DH SDA/SDI | I2C0 SDA |
| 15 | P0.12 | LIS2DH SCL/SPC | I2C0 SCL |
| 16 | P0.13 | Przycisk `+` | Wejście, podciąganie do zasilania, aktywne stanem niskim |
| 17 | P0.14 | Przycisk `-` | Wejście, podciąganie do zasilania, aktywne stanem niskim |
| 20 | P0.17 | Czerwony kanał RGB | Wyjście aktywne stanem niskim, rezystor 510 Ω |
| 21 | P0.18 | Zielony kanał RGB | Wyjście aktywne stanem niskim, rezystor 100 Ω |
| 22 | P0.19 | Niebieski kanał RGB | Wyjście aktywne stanem niskim, rezystor 100 Ω |

Piny P0.05/P0.06 sterują buzzerem różnicowo. Pin P0.06 ma odwróconą
polaryzację w konfiguracji pinctrl, aby wyjścia PWM pracowały w przeciwfazie.

## LIS2DH

| Pin LIS2DH | Sygnał | Połączenie |
|---|---|---|
| 1 | SPC/SCL | P0.12, I2C0 SCL |
| 2 | CS | P0.07; stan wysoki wybiera tryb I2C |
| 3 | SDO/SA0 | P0.08; stan linii zależy od płytki, firmware nie steruje tym pinem |
| 4 | SDA/SDI | P0.11, I2C0 SDA |
| 5 | INT1 | P0.03 |
| 6 | INT2 | P0.04 |
| 7 | VDD_IO | Zasilanie interfejsu cyfrowego |
| 8 | VDD | Zasilanie czujnika |
| 9–14 | GND / piny zarezerwowane | Zgodnie z układem płytki i dokumentacją układu |

I2C0 działa z częstotliwością standardową 100 kHz. Obecna wersja overlayu
deklaruje adres `0x19` i nie konfiguruje P0.08 jako wyjścia. Jest to zgodne z
informacją o podciągnięciu SA0/SDO do VDD_IO odnotowaną w README. Nie należy
włączać napędzania P0.08 stanem niskim, dopóki na płytce nie zostanie potwierdzona
wartość podciągnięcia i brak konfliktu z VDD_IO.

VDD (pin zasilania czujnika) i VDD_IO (pin interfejsu cyfrowego) nie są
elektrycznie opisane ani zmierzone w tym projekcie. LIS2DH ma zakresy zasilania
określone w karcie katalogowej, lecz wartość zastosowaną na tej płytce należy
potwierdzić pomiarem lub schematem. Linia P0.07 CS, magistrala I2C P0.11/P0.12
i przerwania P0.03/P0.04 nie mogą być utrzymywane wysoko, jeśli czujnik jest
odłączony od zasilania, ponieważ mogą zasilać układ pasożytniczo przez diody
ESD. Stan ten należy uwzględnić przy późniejszym dodawaniu wyłączania
zasilania LIS2DH.

## Dioda RGB i przyciski

Dioda RGB ma wspólną anodę, więc kanały są aktywne stanem niskim. W kodzie
inicjalizowane są wszystkie trzy kanały, a po starcie zielony kanał świeci
przez 150 ms.

Overlay definiuje własne węzły `gpio-leds` i `gpio-keys` oraz aliasy
`led-red`, `led-green`, `led-blue`, `sw0` i `sw1`. Dzięki temu kod nie zależy
bezpośrednio od węzłów bazowych `led0`, `led1`, `led2`, `button0` i `button1`
płytki nrf52_dk.

Overlay przypisuje aliasy `sw0` i `sw1` do przycisków P0.13 i P0.14. Są to
wejścia z podciąganiem do zasilania, aktywne po zwarciu do masy. Aplikacja
konfiguruje je jako wejścia, ale nie odczytuje ich ani nie przypisuje im
działania.

## Działanie i zakres weryfikacji

Po starcie aplikacja czeka 200 ms, loguje start przez SEGGER RTT, inicjalizuje
GPIO i sprawdza gotowość LIS2DH oraz sterownika PWM. Gdy czujnik jest gotowy,
wykonuje jeden odczyt `SENSOR_CHAN_ACCEL_XYZ` i zapisuje X/Y/Z do RTT.

Po inicjalizacji, gdy czujnik jest gotowy, zielony kanał świeci przez 150 ms.
Błąd gotowości LIS2DH jest sygnalizowany czerwonym kanałem przez 500 ms, po czym
wszystkie kanały są gaszone i zielony pulser nie jest uruchamiany. Po inicjalizacji
aplikacja przechodzi do spokojnej pętli bez powtarzanego odczytu czujnika.
Gotowość PWM i stan przycisków nie są
automatycznie potwierdzane działaniem, a przyciski są jedynie skonfigurowane.

Fizyczne działanie należy potwierdzić na płytce: obserwować zielony lub czerwony
błysk, komunikaty RTT o stanie czujnika i PWM oraz osobno sprawdzić sygnał na
wyjściach buzzera i reakcję przycisków. Udany build lub transfer SWD nie
potwierdza tych zachowań.

## Potwierdzenie sprzętowe

Po wgraniu obrazu przez ESP32/SWD i reseceniu nRF52832 potwierdzono na płytce:

- zielony błysk po inicjalizacji,
- komunikat RTT `LIS2DH ready on I2C0 (SCL=P0.12, SDA=P0.11, ADDR=0x19)`,
- pojedynczy odczyt X/Y/Z z LIS2DH w logach RTT.

Odczyt osi jest logowany przez `sensor_value_to_double()` i `%f`.
`CONFIG_CBPRINTF_FP_SUPPORT=y` włącza obsługę liczb zmiennoprzecinkowych w
Zephyr cbprintf/RTT, aby backend nie zastępował wartości komunikatem `*float*`.
