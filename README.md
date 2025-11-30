Zrobiłem za pomocą gemini-cli fajny programik o prostej funkcjonalności.
Odczytuje aktualną godzinę w systemie Windows syntezą mowy.
# Jak to działa?
Program gdy się uruchomi ogłasza domyślną syntezą mowy że został uruchomiony.
Program uruchamia się w zasobniku skąd wchodzimy prawym kontekstowym aby wybrać opcje.
Jest opcja do włączania i wyłączania.
Opcja do wymowy aktualnego czasu.
Ustawienia no i wyjście.
W Ustawieniach jest cała konfiguracja
Wybór opcji wykonujemy w otwartym oknie terminala.
Wystarczy na klawiaturze wybrać cyferkę i enter.
Ogólnie tam wybieramy lub wpisujemy wartość cyfrą i enter.
Na początku jest wybór syntezatora sapi który jest zainstalowany w systemie.
Do każdej syntezy jest przyporządkowana cyfra od 1 w górę.
Następnie mamy prędkość od 0 do 10.
Następnie wybieramy interwał wypowiedzi.
1. co minutę.
2. Co 15 minut.
3. co pół godziny.
4. Co pełną godzinę.
Następnie wybieramy od kiedy do kiedy ma ogłaszać godzinę.
Przydaje się to wtedy gdy chcemy aby w nocy nam nie gadało.
Wpisujemy wartość od 0 do 23.
Jak wpiszemy dwa razy 0 to będzie nam gadało 24 na dobę.
Dajemy enter i zamykamy okno terminala.
Program działa w tle gdyż jest w zasobniku systemowym tam obok sieci, głośności, zegara i tak dalej.
Powinien działać na każdym systemie. Windows.
# Jak skompilować?
Zrób to za pomocą gemini-cli.
Skopiuj ten projekt wpisując
git clone https://github.com/turekcom/czasomierzgpp
ściągamy gemini-cli
npm install -g @google/gemini-cli
Wchodzimy w katalog projektu i wpisujemy gemini.
Logujemy się kontem google przez przeglądarkę i po pomyślnym zalogowaniu wpisujemy mu coś takiego.
Skompiluj mi projekt napisany w c++ na exe i powinien sam to zrobić.
# Wymagania
Instalacja cmake, visual studio z pakietami programistycznymi, github, i może coś więcej.
A z resztą zapytaj się gemini to ci powie.

Pozdrawiam.
Grzegorz Turek.
