# TODO

## Wersja sprzętu

- [ ] Ustalić rewizję PCB pilota z oznaczenia płytki lub schematu; repozytorium
  obecnie jej nie podaje.

## Namierzanie pinów akcelerometru

- [x] Zweryfikować na płytce start `zephyr-template`: zielony LED, gotowość
  LIS2DH na I2C0 pod 0x19 oraz wykonanie odczytu próbki X/Y/Z do RTT.
- [x] Włączyć `CONFIG_CBPRINTF_FP_SUPPORT=y` i przywrócić logowanie osi przez
  `%f`/`sensor_value_to_double()`, aby RTT wyświetlał liczbowy wynik.
- [ ] Potwierdzić schematycznie i pomiarowo napięcia VDD i VDD_IO LIS2DH oraz stan
  podłączenia P0.07/CS i P0.08/SA0. Przed dodaniem zasilania sterowanego sprawdzić
  ryzyko pasożytniczego zasilania przez I2C i piny przerwań.
- [x] Potwierdzić podłączenie magistrali I2C LIS2DH:
  SCL P0.12, SDA P0.11, adres 0x19.
- [x] Potwierdzić funkcję SA0/SDO podciągniętej do VDD_IO.
- [x] Zweryfikować fizycznie odczyty X/Y/Z i zmianę kolorów RGB na płytce:
  dominacja X -> czerwony, Y -> zielony, Z -> niebieski.
- [ ] Odszukać i potwierdzić sygnał wybudzenia akcelerometru, jeśli jest podłączony
  do INT1/INT2 lub innemu pinowi nRF52.
- [ ] Skonfigurować LIS2DH w urządzeniu, aby zdarzenie ruchu było raportowane na
  INT1/P0.03, i potwierdzić przerwanie w `firmware/zephyr-template`.
- [ ] Zaimplementować i przetestować pojedynczy/dwukrotny/długi stan przycisku
  oraz priorytetową kolejkę LED/buzzera; obecny szkielek jest skompilowany, ale
  wymagane jest potwierdzenie sprzętowe obu przycisków.
- [ ] Dodać dostarczony i testowalny format przychodzącego statusu BLE: zdefiniować
  bezpieczne limity wartości, parsowanie, priorytety i zachowanie po utracie pakietu.
- [ ] Wybierać między krótkim skanowaniem a GATT/connectable. Nie zakładać
  ciągłego skanowania ani że BTHome obsługuje dowolne komendy w obie strony.
- [ ] Zweryfikować sprzętowo SYSTEM OFF i wybudzanie ruchem w projekcie
  `firmware/accelerometer-wake-test`: zmierzyć pobór całej płytki i potwierdzić,
  że ruch podnosi P0.03 i wybudza nRF52832, oraz sprawdzić odczyt historii FIFO
  przez RTT i ponowne uzbrojenie Stream-to-FIFO.

## Przyciski

- [x] Potwierdzić mapowanie przycisków na P0.14/P0.15 (potwierdzone przez
  użytkownika).

## Buzzer

- [x] Potwierdzić fizyczne mapowanie buzzera: pin 7 -> P0.05, pin 8 -> P0.06.
- [ ] Zweryfikować sprzętowo regulację 3000–5000 Hz, przeciwfazę P0.05/P0.06,
  H0H1 oraz kolorami LED zakresy częstotliwości projektu `firmware/buzzer-test`.
- [ ] Wyznaczyć rezonans urządzenia HYG1203A i zapisać potwierdzoną częstotliwość
  oraz wynik pomiaru decybelomierzem.
- [ ] Dodać dwukierunkową sygnalizację stanów przez buzzer i diodę/LED:
  zdarzenia wychodzące z pilota do Home Assistant oraz potwierdzenia lub stany
  przychodzące z Home Assistant lub innych systemów.
- [ ] Ustalić priorytety i zachowania podczas konfliktu sygnałów, np. alarm,
  potwierdzenie, utrata połączenia i tryb uśpienia.

## Firmware i narzędzia

- [ ] Wykonać ręcznie i potwierdzić na płytce scenariusze
  `tools/run_bench_scenario.py`: oba przyciski, ruch INT1, drugi ruch w cooldownie
  oraz odbiór i działanie ramki `PLT1`; potwierdzić przez log RTT i ramki
  `bleak` w każdym scenariuszu.
- [ ] Uzupełnić dokumentację API ESP32_nRF52_SWD o wszystkie dostępne operacje.
- [ ] Dodawać przykłady poleceń zachowujące zgodność składni między Linuxem i
  PowerShell.
- [x] Zweryfikować instrukcje przywracania flash i UICR na rzeczywistym urządzeniu.
- [x] Potwierdzić sprzętowo rozgłaszanie `nRF52_Test_BLE` po wgraniu SoftDevice
  S132 i firmware przez ESP32/SWD.
- [x] Potwierdzić sprzętowo rozgłaszanie `nRF52_Zephyr_BLE` po zbudowaniu i wgraniu
  projektu `firmware/ble-zephyr` przez ESP32/SWD.
- [ ] Dodać bezpośredni endpoint ESP32 do pobierania RAM jako `.bin`, aby nie
  musieć pobierać zrzutu przez uwierzytelniony edytor SPIFFS.
- [ ] Jeśli urządzenie nie uruchamia po SWD, sprawdzić APPROTECT i wykonać
  pełne wymazanie przed ponownym flashowaniem.

## NFC

- [ ] Zwizualizować płytkę od strony komponentów i ścieżek, aby sprawdzić
  obecność cewki NFC oraz rezystorów/mostków przy P0.09 i P0.10.
- [ ] Odczytać UICR `NFCPINS` i potwierdzić, czy piny 9 i 10 są skonfigurowane
  jako interfejs NFC, czy GPIO.
- [ ] Jeśli cewki nie ma, ocenić dostępne miejsce i możliwość dodania zewnętrznej
  anteny NFC-A ze ścieżkami NFC1/NFC2 oraz elementami dopasowującymi zgodnymi
  z referencyjnym układem Nordic.
- [ ] Po dodaniu i zaprojektowaniu anteny zweryfikować odczyt w telefonie,
  wake-on-field oraz, jeśli używany, Touch-to-Pair.

## ANT+

- [ ] Potwierdzić, że docelowy wariant firmware i nRF52832 umożliwiają wybranie
  SoftDevice/stacku ANT przez obsługiwane SDK i narzędzia.
- [ ] Sprawdzić licencję, wymagania EULA i klucz licencyjny przed komercyjnym
  użyciem ANT/ANT+.
- [ ] Zbudować i uruchomić minimalny test transmisji i odbioru ANT na pilotach
  lub kompatybilnym urządzeniu testowym.
- [ ] Jeśli wymagane równoczesne BLE i ANT, zweryfikować obsługę wariantu
  concurrent SoftDevice oraz zachowanie zużycia energii.
