# Czasomierz Głosowy (Windows, C++)

Aplikacja działa w zasobniku systemowym i ogłasza aktualną godzinę syntezą mowy SAPI w wybranym interwale.

## Najważniejsze funkcje

- działanie w tle (ikona w trayu)
- odczyt godziny co: 1 / 15 / 30 / 60 minut
- zakres czasu ogłaszania: start i koniec (godzina + minuta)
- wybór syntezatora SAPI i prędkości mowy
- zapamiętywanie ustawień w `%APPDATA%\\CzasomierzGlosowy\\settings.json`
- stabilny wybór głosu po identyfikatorze `voice_id` (nowe instalacje głosów nie zmieniają wybranego głosu)

## Sterowanie w trayu

- `PPM` lub pojedynczy `Enter` na ikonie: wypowiedz aktualną godzinę
- `LPM` lub szybki podwójny `Enter` na ikonie: otwórz menu kontekstowe

## Menu kontekstowe

Dostępne opcje:
- włącz/wyłącz ogłoszenia
- powiedz czas teraz
- rozwijane podmenu:
  - syntezator
  - prędkość
  - interwał
- ustawienia
- zamknij

## Okno ustawień (GUI)

Okno jest zbudowane na kontrolkach Win32 (`STATIC`, `COMBOBOX`, `BUTTON`) i jest dostępne dla czytników ekranu.

Zawiera:
- wybór syntezatora
- wybór prędkości
- wybór interwału
- czas rozpoczęcia ogłaszania (`HH:MM`)
- czas zakończenia ogłaszania (`HH:MM`)
- przyciski `Zapisz` i `Anuluj`

Przy zmianie syntezatora i prędkości odtwarzana jest próbka głosu.

## Wymagania uruchomieniowe

- Windows 10/11
- systemowa obsługa SAPI 5 (wbudowana w Windows)
- co najmniej jeden zainstalowany głos SAPI

## Szybki start (gotowy EXE)

Gotowy plik do uruchomienia znajduje się w katalogu `dist/`:
- `dist/CzasomierzCpp.exe`

Wersja release jest budowana ze statycznym runtime MSVC (`/MT`), dzięki czemu nie wymaga osobnej instalacji Microsoft Visual C++ Redistributable.

## Kompilacja ze źródeł

### Visual Studio 2022 + CMake

```powershell
cmake -S . -B build
cmake --build build --config Release
```

Plik wynikowy:
- `build/Release/CzasomierzCpp.exe`

## Licencja

Projekt jest udostępniany na warunkach z pliku [LICENSE](LICENSE).
