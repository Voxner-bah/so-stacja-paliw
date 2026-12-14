#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

#define LICZBA_KIEROWCOW_DOMYSLNIE 16
#define MAX_PULA_KIEROWCOW 500

/* Ustawienie poczatkowego stanu stacji */
static void inicjalizuj_stacje(StanStacji *stacja, int max_kierowcow,
                               int skala_ms, int godzina_start) {
    int i;
    int min_kas = (godzina_start >= 9 && godzina_start < 18) ? 2 : 1;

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
        stacja->kasy[i].czynna = (i < min_kas) ? 1 : 0;
        stacja->kasy[i].dlugosc_kolejki = 0;
        stacja->kasy[i].pid_kasjera = 0;
    }

    stacja->pid_main = getpid();
    stacja->pid_kierownika = 0;
    stacja->zajete_miejsca_parkingowe = 0;
    stacja->czekajacy_parking_prio = 0;
    stacja->czekajacy_parking_bistro = 0;
    stacja->aktywni_kierowcy = 0;
    stacja->obsluzeni_kierowcy = 0;
    stacja->max_kierowcow = max_kierowcow;
    stacja->czynne_kasy = min_kas;
    stacja->godzina_symulacji = godzina_start;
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

/* Sprawdzenie czy PID nalezy do stalego procesu obslugi (kierownik/kasjer) */
static int czy_proces_obslugi(pid_t pid, pid_t pid_kierownika, const pid_t *pidy_kasjerow) {
    int i;
    if (pid == pid_kierownika) {
        return 1;
    }
    for (i = 0; i < LICZBA_KAS; i++) {
        if (pid == pidy_kasjerow[i]) {
            return 1;
        }
    }
    return 0;
}

/* Odbior zakonczonych procesow potomnych (blokujaco lub WNOHANG) */
static int odbierz_potomkow(int opcje, pid_t pid_kierownika, const pid_t *pidy_kasjerow,
                            int *zywi_kierowcy, int *odebrani_kierowcy, int *pozostala_obsluga) {
    int status;
    int odebrano = 0;

    while (1) {
        pid_t pid = waitpid(-1, &status, opcje);
        if (pid > 0) {
            odebrano++;
            if (czy_proces_obslugi(pid, pid_kierownika, pidy_kasjerow)) {
                if (*pozostala_obsluga > 0) {
                    (*pozostala_obsluga)--;
                }
            } else {
                if (*zywi_kierowcy > 0) {
                    (*zywi_kierowcy)--;
                }
                (*odebrani_kierowcy)++;
            }
            if (opcje == 0) {
                break;
            }
            continue;
        }
        if (pid == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == ECHILD) {
            break;
        }
        blad_systemowy("waitpid");
    }

    return odebrano;
}

        }
    }
}

/* Wyslanie sygnalu zakonczenia pracy do wszystkich kas */
static void zakoncz_kasy(const ZasobyIPC *ipc) {
    KomunikatPlatnosci koniec;
    int i;

    memset(&koniec, 0, sizeof(koniec));
    koniec.mtype = MSG_TYP_KONIEC;

    for (i = 0; i < LICZBA_KAS; i++) {
        koniec.id_kasy = i + 1;
        msg_wyslij(ipc->msg_kasy_id[i], &koniec,
                   sizeof(KomunikatPlatnosci) - sizeof(long));
    }
}

/* Odbieranie zakonczonych procesow potomnych */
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
    ZasobyIPC ipc;
    pid_t pidy_kierowcow[MAX_PULA_KIEROWCOW];
    int max_kierowcow = MAX_KIEROWCOW_DOMYSLNIE;
    int skala_ms = SKALA_CZASU_DOMYSLNIE_MS;
    int liczba_kierowcow = LICZBA_KIEROWCOW_DOMYSLNIE;
    int pozostale_procesy = 0;
    int obsluzeni = 0;
    int i;
    char bufor_id[16];

    if (argc >= 2) {
        max_kierowcow = wczytaj_int(argv[1], 1, 100, "max_kierowcow");
    }
    if (argc >= 3) {
        skala_ms = wczytaj_int(argv[2], 1, 5000, "skala_czasu_ms");
    }
    if (argc >= 4) {
        liczba_kierowcow = wczytaj_int(argv[3], 1, MAX_PULA_KIEROWCOW, "liczba_kierowcow");
    }

    sprawdz_limit_procesow(liczba_kierowcow + LICZBA_KAS + 5);

    log_inicjalizuj();
    ipc_utworz(&ipc, max_kierowcow);

    sem_opusc(ipc.sem_id, SEM_STAN);
    inicjalizuj_stacje(ipc.stacja, max_kierowcow, skala_ms);
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "MAIN",
                  "Utworzono IPC (shm=%d, sem=%d, msg_kasy=[%d,%d,%d], msg_odp=%d). Limit=%d, skala=%d ms, pula=%d.",
                  ipc.shm_id, ipc.sem_id,
                  ipc.msg_kasy_id[0], ipc.msg_kasy_id[1], ipc.msg_kasy_id[2],
                  ipc.msg_odp_id, max_kierowcow, skala_ms, liczba_kierowcow);

    uruchom_proces("./kierownik", "kierownik", NULL);
    pozostale_procesy++;

    for (i = 0; i < LICZBA_KAS; i++) {
        snprintf(bufor_id, sizeof(bufor_id), "%d", i + 1);
        uruchom_proces("./kasjer", "kasjer", bufor_id);
        pozostale_procesy++;
    }

    for (i = 0; i < liczba_kierowcow; i++) {
        pidy_kierowcow[i] = uruchom_proces("./kierowca", "kierowca", NULL);
    }

    czekaj_na_kierowcow(pidy_kierowcow, liczba_kierowcow);
    zakoncz_kasy(&ipc);
    czekaj_na_procesy(pozostale_procesy);

    sem_opusc(ipc.sem_id, SEM_STAN);
    obsluzeni = ipc.stacja->obsluzeni_kierowcy;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "MAIN",
                  "Koniec symulacji. Obsluzeni kierowcy: %d. Usuwam zasoby IPC.", obsluzeni);

    ipc_usun(&ipc);
    return 0;
}
