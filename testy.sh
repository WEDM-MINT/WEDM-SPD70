#!/bin/bash
# Testy projektu SPD70 (uruchamiane przed commitem).
set -e
cd "$(dirname "$0")"
gcc -Wall -Werror -o /tmp/spd70_test_polecenia firmware/aplikacja/testy/test_polecenia.c firmware/aplikacja/polecenia.c
/tmp/spd70_test_polecenia
gcc -Wall -Werror -Wno-misleading-indentation -o /tmp/spd70_test_obroty firmware/aplikacja/testy/test_obroty.c firmware/aplikacja/obroty.c -lm
/tmp/spd70_test_obroty
gcc -Wall -Werror -o /tmp/spd70_test_strony firmware/aplikacja/testy/test_strony.c firmware/aplikacja/strony.c firmware/aplikacja/obroty.c
/tmp/spd70_test_strony
python3 -c "import ast,sys; [ast.parse(open(f).read()) for f in sys.argv[1:]]" narzedzia/*.py && echo "PYTHON OK"
gcc -Wall -Werror -o /tmp/spd70_test_wlasny firmware/aplikacja/testy/test_wlasny.c firmware/aplikacja/wlasny.c firmware/aplikacja/obroty.c -lm
/tmp/spd70_test_wlasny
# podglad dla PC - ramki w czujniku i dekoder na PC
gcc -Wall -Werror -o /tmp/spd70_test_podglad firmware/aplikacja/testy/test_podglad.c firmware/aplikacja/podglad.c firmware/aplikacja/obroty.c -lm
/tmp/spd70_test_podglad
python3 narzedzia/test_dekoder.py /tmp/spd70_test_podglad
# hamowanie, serie postojow, reszta, START od 2 probek, okno rytmu
gcc -Wall -Werror -Wno-misleading-indentation -o /tmp/spd70_test_v29 firmware/aplikacja/testy/test_v29.c firmware/aplikacja/wlasny.c -lm
/tmp/spd70_test_v29
python3 narzedzia/test_ble_czujniki.py
# dynamiczny odstep probek - symulacja kola 2-60 km/h, 3 obwody (narzedzia/sim_dyn.c; pelna tabela: bez -t)
gcc -Wall -Werror -Wno-misleading-indentation -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-function -o /tmp/spd70_sim_dyn narzedzia/sim_dyn.c firmware/aplikacja/obroty.c firmware/aplikacja/wlasny.c -I firmware/aplikacja -lm
/tmp/spd70_sim_dyn -t
# czas i budzik (przewiniecie 24/32 bity, warunek snu), blad predkosci protokolu wlasnego 10-100 km/h,
# obroty_odstep (ruch, postoj, ODR, rozgeszczenie), WL_CO/WL_ILE; testy na mutacje (kazda mutacja musi wywalic test)
gcc -Wall -Werror -o /tmp/spd70_test_hm firmware/aplikacja/testy/test_harmonogram.c firmware/aplikacja/harmonogram.c
/tmp/spd70_test_hm
gcc -Wall -Werror -Wno-misleading-indentation -Wno-unused-but-set-variable -Wno-unused-variable -o /tmp/spd70_test_v31 firmware/aplikacja/testy/test_v31.c firmware/aplikacja/wlasny.c firmware/aplikacja/obroty.c -lm
/tmp/spd70_test_v31
firmware/aplikacja/testy/mutacje.sh > /tmp/spd70_mutacje.txt || { cat /tmp/spd70_mutacje.txt; exit 1; }
echo "MUTACJE OK ($(grep -c ^zabita /tmp/spd70_mutacje.txt) zabitych)"
