#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common.h"
#include "utils.h"

/* Ustawienie poczatkowego stanu stacji */
static void inicjalizuj_stacje(StanStacji *stacja, int max_kierowcow, int skala_ms) {
    int i;

    for (i = 0; i < LICZBA_STANOWISK; i++) {
        stacja->stanowiska[i].id = i + 1;
        stacja->stanowiska[i].otwarte = 1;
        stacja->stanowiska[i].zajete = 0;
        stacja->stanowiska[i].licznik_zero = 1;
        stacja->stanowiska[i].dlugosc_kolejki = 0;
        stacja->stanowiska[i].obecny_kierowca = 0;
    }

    for (i = 0; i < LICZBA_KAS; i++) {
        stacja->kasy[i].id = i + 1;
        stacja->kasy[i].strefa_bistro = (i == 0) ? 1 : 0;
        stacja->kasy[i].czynna = (i < 2) ? 1 : 0;
        stacja->kasy[i].dlugosc_kolejki = 0;
        stacja->kasy[i].pid_kasjera = 0;
    }

    stacja->zajete_miejsca_parkingowe = 0;
    stacja->aktywni_kierowcy = 0;
    stacja->max_kierowcow = max_kierowcow;
    stacja->czynne_kasy = 2;
    stacja->godzina_symulacji = 9;
    stacja->skala_czasu_ms = skala_ms;
    stacja->stacja_otwarta = 1;
    stacja->alarm_pozarowy = 0;
}

/* Uruchomienie procesu potomnego */
static pid_t uruchom_proces(const char *sciezka, const char *nazwa, const char *arg1) {
    pid_t pid = fork();

    if (pid == -1) {
        blad_systemowy("fork");
    }

    if (pid == 0) {
        if (arg1 != NULL) {
            execl(sciezka, nazwa, arg1, (char *)NULL);
        } else {
            execl(sciezka, nazwa, (char *)NULL);
        }
        blad_systemowy("execl");
    }

    return pid;
}

/* Odbieranie zakonczonych procesow potomnych wer bespieczna */
static void czekaj_na_procesy(int liczba_procesow) {
    int zakonczone = 0;
    int status;

    while (zakonczone < liczba_procesow) {
        pid_t pid = waitpid(-1, &status, 0);
        if (pid == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == ECHILD) {
                break;
            }
            blad_systemowy("waitpid");
        }
        zakonczone++;
    }
}

int main(int argc, char *argv[]) {
    int max_kierowcow = MAX_KIEROWCOW_DOMYSLNIE;
    int skala_ms = SKALA_CZASU_DOMYSLNIE_MS;
    int liczba_testowych_kierowcow;
    int uruchomione = 0;
    int i;
    StanStacji stacja;
    char bufor_id[16];

    if (argc >= 2) {
        max_kierowcow = wczytaj_int(argv[1], 1, 100, "max_kierowcow");
    }
    if (argc >= 3) {
        skala_ms = wczytaj_int(argv[2], 1, 5000, "skala_czasu_ms");
    }

    sprawdz_limit_procesow(max_kierowcow + LICZBA_KAS + 5);
    inicjalizuj_stacje(&stacja, max_kierowcow, skala_ms);

    printf("[MAIN PID=%d] Start symulacji (limit=%d, skala=%d ms)\n",
           getpid(), stacja.max_kierowcow, stacja.skala_czasu_ms);
    fflush(stdout);

    uruchom_proces("./kierownik", "kierownik", NULL);
    uruchomione++;

    for (i = 0; i < LICZBA_KAS; i++) {
        snprintf(bufor_id, sizeof(bufor_id), "%d", i + 1);
        stacja.kasy[i].pid_kasjera = uruchom_proces("./kasjer", "kasjer", bufor_id);
        uruchomione++;
    }

    liczba_testowych_kierowcow = (max_kierowcow < 5) ? max_kierowcow : 5;
    for (i = 0; i < liczba_testowych_kierowcow; i++) {
        uruchom_proces("./kierowca", "kierowca", NULL);
        uruchomione++;
    }

    czekaj_na_procesy(uruchomione);
    printf("[MAIN PID=%d] Wszystkie procesy potomne (%d) zakonczyly prace.\n",
           getpid(), uruchomione);

    return 0;
}
