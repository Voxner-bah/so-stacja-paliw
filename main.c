#include <errno.h>
#include <signal.h>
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

#define MAX_PULA_KIEROWCOW 500
#define GODZINA_START_DOMYSLNA 9
#define BUFOR_PROCESOW_KIEROWCOW 16

static volatile sig_atomic_t g_zamknij_wjazd = 0;
static volatile sig_atomic_t g_alarm_pozarowy = 0;

/* Obsluga sygnalow sterujacych w procesie glownym */
static void obsluga_sygnalu(int sig) {
    if (sig == SIGTERM) {
        g_zamknij_wjazd = 1;
    } else if (sig == SIGINT || sig == SIGQUIT) {
        g_alarm_pozarowy = 1;
        g_zamknij_wjazd = 1;
    }
}

/* Rejestracja handlerow sygnalow bez SA_RESTART (aby przerywaly waitpid/nanosleep) */
static void zarejestruj_sygnaly(void) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_sygnalu;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGTERM, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGTERM)");
    }
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGINT)");
    }
    if (sigaction(SIGQUIT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGQUIT)");
    }

    /* SIGALRM sluzy do budzenia kierowcow przy zmianie stanowisk; reszta go ignoruje */
    sa.sa_handler = SIG_IGN;
    if (sigaction(SIGALRM, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGALRM)");
    }
}

/* Zegar monotoniczny (nie cofa sie przy zmianie czasu systemowego) - do uplywu czasu symulacji */
static long long czas_monotoniczny_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1) {
        blad_systemowy("clock_gettime");
    }
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

/* Ustawienie poczatkowego stanu stacji */
static void inicjalizuj_stacje(StanStacji *stacja, int max_kierowcow,
                               int skala_ms, int godzina_start, pid_t pgid_sym) {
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
    stacja->pgid_symulacji = pgid_sym;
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
    stacja->sygnal_stanowisko = 1;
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
                            int *kierownik_zyje, int *zywi_kierowcy,
                            int *odebrani_kierowcy, int *pozostala_obsluga) {
    int status;
    int odebrano = 0;

    while (1) {
        pid_t pid = waitpid(-1, &status, opcje);
        if (pid > 0) {
            odebrano++;
            if (czy_proces_obslugi(pid, pid_kierownika, pidy_kasjerow)) {
                if (pid == pid_kierownika) {
                    *kierownik_zyje = 0;
                }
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
            if (opcje == 0 && (g_zamknij_wjazd || g_alarm_pozarowy)) {
                break;
            }
            continue;
        }
        if (errno == ECHILD) {
            break;
        }
        blad_systemowy("waitpid");
    }

    return odebrano;
}

/* Reakcja na sygnaly SIGTERM (zamkniecie wjazdu) oraz SIGINT/SIGQUIT (pozar) */
static void obsluz_stan_sygnalow(ZasobyIPC *ipc, pid_t pgid_sym,
                                 int *obsluzono_term, int *obsluzono_pozar,
                                 int *cel_kierowcow, int wygenerowani) {
    int shm_otwarta;
    int shm_pozar;

    sem_opusc(ipc->sem_id, SEM_STAN);
    if (g_alarm_pozarowy) {
        ipc->stacja->alarm_pozarowy = 1;
        ipc->stacja->stacja_otwarta = 0;
    } else if (g_zamknij_wjazd) {
        ipc->stacja->stacja_otwarta = 0;
    }
    shm_otwarta = ipc->stacja->stacja_otwarta;
    shm_pozar = ipc->stacja->alarm_pozarowy;
    sem_podnies(ipc->sem_id, SEM_STAN);

    if (shm_pozar && !(*obsluzono_pozar)) {
        *obsluzono_pozar = 1;
        *obsluzono_term = 1;
        *cel_kierowcow = wygenerowani;

        log_zdarzenie(ipc->sem_id, "MAIN",
                      "ALARM POZAROWY (SIGINT/SIGQUIT) - natychmiastowa ewakuacja stacji!");

        if (pgid_sym == getpid()) {
            if (kill(-pgid_sym, SIGINT) == -1 && errno != ESRCH) {
                perror("kill(-pgid, SIGINT)");
            }
        }
    } else if (!shm_otwarta && !(*obsluzono_term)) {
        *obsluzono_term = 1;
        *cel_kierowcow = wygenerowani;

        log_zdarzenie(ipc->sem_id, "MAIN",
                      "SYGNAL SIGTERM - zamknieto wjazd (wygenerowano=%d). Oczekiwanie na obecnych kierowcow.",
                      wygenerowani);
    }
}

/* Aktualizacja zegara symulacji (1 godzina symulacyjna = 6 * skala_czasu_ms ms) */
static void aktualizuj_zegar(ZasobyIPC *ipc, long long start_ms, int godzina_start,
                             int skala_ms, int *ostatnia_godzina) {
    long long uplynelo_ms = czas_monotoniczny_ms() - start_ms;
    long long ms_na_godzine = (long long)skala_ms * 6LL;
    int nowa_godzina;
    ZmianaKas zmiana;

    if (ms_na_godzine < 1) {
        ms_na_godzine = 1;
    }
    nowa_godzina = (godzina_start + (int)(uplynelo_ms / ms_na_godzine)) % 24;

    if (nowa_godzina == *ostatnia_godzina) {
        return;
    }

    sem_opusc(ipc->sem_id, SEM_STAN);
    ipc->stacja->godzina_symulacji = nowa_godzina;
    sem_podnies(ipc->sem_id, SEM_STAN);

    *ostatnia_godzina = nowa_godzina;
    log_zdarzenie(ipc->sem_id, "MAIN",
                  "Zegar symulacji: %02d:00 (tryb=%s).",
                  nowa_godzina, (nowa_godzina >= 9 && nowa_godzina < 18) ? "DZIEN" : "NOC");

    if (ipc_skaluj_kasy(ipc, 0, 1, &zmiana)) {
        if (zmiana.otwarta_kasa > 0) {
            log_zdarzenie(ipc->sem_id, "MAIN",
                          "Zmiana godziny (%02d:00) - otwarto kase %d (K=%d, N=%d).",
                          zmiana.godzina, zmiana.otwarta_kasa,
                          zmiana.suma_kolejek, zmiana.czynne_kasy);
        } else if (zmiana.zamknieta_kasa > 0) {
            log_zdarzenie(ipc->sem_id, "MAIN",
                          "Zmiana godziny (%02d:00) - zamykanie kasy %d (K=%d, N=%d).",
                          zmiana.godzina, zmiana.zamknieta_kasa,
                          zmiana.suma_kolejek, zmiana.czynne_kasy);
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
        msg_wyslij_przerywalny(ipc->msg_kasy_id[i], &koniec,
                               sizeof(KomunikatPlatnosci) - sizeof(long));
    }
}

int main(int argc, char *argv[]) {
    ZasobyIPC ipc;
    pid_t pid_kierownika;
    pid_t pidy_kasjerow[LICZBA_KAS];
    pid_t pgid_sym;
    int max_kierowcow = MAX_KIEROWCOW_DOMYSLNIE;
    int skala_ms = SKALA_CZASU_DOMYSLNIE_MS;
    int liczba_kierowcow;
    int wygenerowani = 0;
    int godzina_start = GODZINA_START_DOMYSLNA;
    int limit_zywych;
    int zywi_kierowcy = 0;
    int odebrani_kierowcy = 0;
    int pozostala_obsluga = 0;
    int kierownik_zyje = 0;
    int obsluzono_term = 0;
    int obsluzono_pozar = 0;
    int ostatnia_godzina;
    int obsluzeni = 0;
    int i;
    long long start_ms;
    char bufor_id[16];

    srand((unsigned int)(time(NULL) ^ getpid()));

    /* Utworzenie wlasnej grupy procesow dla bezpiecznego rozsylania sygnalow */
    if (setpgid(0, 0) == -1 && errno != EPERM) {
        blad_systemowy("setpgid");
    }
    pgid_sym = getpgrp();
    zarejestruj_sygnaly();

    if (argc >= 2) {
        max_kierowcow = wczytaj_int(argv[1], 1, 100, "max_kierowcow");
    }
    if (argc >= 3) {
        skala_ms = wczytaj_int(argv[2], 1, 5000, "skala_czasu_ms");
    }
    if (argc >= 4) {
        liczba_kierowcow = wczytaj_int(argv[3], 1, MAX_PULA_KIEROWCOW, "liczba_kierowcow");
    } else {
        /* Losowa wieksza pula pojazdow niz limit jednoczesnych na stacji */
        int min_pula = max_kierowcow + 15;
        int max_pula = max_kierowcow + 45;
        if (min_pula > MAX_PULA_KIEROWCOW) min_pula = MAX_PULA_KIEROWCOW;
        if (max_pula > MAX_PULA_KIEROWCOW) max_pula = MAX_PULA_KIEROWCOW;
        liczba_kierowcow = min_pula + (rand() % (max_pula - min_pula + 1));
    }
    if (argc >= 5) {
        godzina_start = wczytaj_int(argv[4], 0, 23, "godzina_start");
    }

    limit_zywych = max_kierowcow + BUFOR_PROCESOW_KIEROWCOW;
    if (limit_zywych > liczba_kierowcow) {
        limit_zywych = liczba_kierowcow;
    }
    sprawdz_limit_procesow(limit_zywych + LICZBA_KAS + 5);

    log_inicjalizuj();
    ipc_utworz(&ipc, max_kierowcow);

    sem_opusc(ipc.sem_id, SEM_STAN);
    inicjalizuj_stacje(ipc.stacja, max_kierowcow, skala_ms, godzina_start, pgid_sym);
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "MAIN",
                  "Utworzono IPC (shm=%d, sem=%d, msg_kasy=[%d,%d,%d], msg_odp=%d, pgid=%d). Limit=%d, skala=%d ms, pula=%d, start=%02d:00.",
                  ipc.shm_id, ipc.sem_id,
                  ipc.msg_kasy_id[0], ipc.msg_kasy_id[1], ipc.msg_kasy_id[2],
                  ipc.msg_odp_id, (int)pgid_sym,
                  max_kierowcow, skala_ms, liczba_kierowcow, godzina_start);

    pid_kierownika = uruchom_proces("./kierownik", "kierownik", NULL);
    kierownik_zyje = 1;
    pozostala_obsluga++;

    for (i = 0; i < LICZBA_KAS; i++) {
        snprintf(bufor_id, sizeof(bufor_id), "%d", i + 1);
        pidy_kasjerow[i] = uruchom_proces("./kasjer", "kasjer", bufor_id);
        pozostala_obsluga++;
    }

    start_ms = czas_monotoniczny_ms();
    ostatnia_godzina = godzina_start;

    /* Kontrolowane generowanie kierowcow z biezacym odbieraniem zakonczonych procesow */
    while (wygenerowani < liczba_kierowcow) {
        int max_odstep;

        obsluz_stan_sygnalow(&ipc, pgid_sym, &obsluzono_term, &obsluzono_pozar,
                             &liczba_kierowcow, wygenerowani);
        if (wygenerowani >= liczba_kierowcow) {
            break;
        }

        odbierz_potomkow(WNOHANG, pid_kierownika, pidy_kasjerow,
                         &kierownik_zyje, &zywi_kierowcy, &odebrani_kierowcy, &pozostala_obsluga);

        while (zywi_kierowcy >= limit_zywych && wygenerowani < liczba_kierowcow) {
            odbierz_potomkow(0, pid_kierownika, pidy_kasjerow,
                             &kierownik_zyje, &zywi_kierowcy, &odebrani_kierowcy, &pozostala_obsluga);
            obsluz_stan_sygnalow(&ipc, pgid_sym, &obsluzono_term, &obsluzono_pozar,
                                 &liczba_kierowcow, wygenerowani);
            if (!obsluzono_pozar) {
                aktualizuj_zegar(&ipc, start_ms, godzina_start, skala_ms, &ostatnia_godzina);
            }
        }
        if (wygenerowani >= liczba_kierowcow) {
            break;
        }

        uruchom_proces("./kierowca", "kierowca", NULL);
        wygenerowani++;
        zywi_kierowcy++;

        aktualizuj_zegar(&ipc, start_ms, godzina_start, skala_ms, &ostatnia_godzina);

        max_odstep = skala_ms / 8;
        if (max_odstep > 0) {
            spij_ms_przerywalne(rand() % (max_odstep + 1), &g_zamknij_wjazd);
        }
    }

    /* Oczekiwanie na zakonczenie wszystkich wygenerowanych kierowcow */
    while (odebrani_kierowcy < wygenerowani) {
        odbierz_potomkow(0, pid_kierownika, pidy_kasjerow,
                         &kierownik_zyje, &zywi_kierowcy, &odebrani_kierowcy, &pozostala_obsluga);
        obsluz_stan_sygnalow(&ipc, pgid_sym, &obsluzono_term, &obsluzono_pozar,
                             &liczba_kierowcow, wygenerowani);
        if (!obsluzono_pozar) {
            aktualizuj_zegar(&ipc, start_ms, godzina_start, skala_ms, &ostatnia_godzina);
        }
    }

    int zamykanie_term = obsluzono_term;

    if (!obsluzono_pozar) {
        sem_opusc(ipc.sem_id, SEM_STAN);
        ipc.stacja->stacja_otwarta = 0;
        sem_podnies(ipc.sem_id, SEM_STAN);

        if (kierownik_zyje) {
            if (kill(pid_kierownika, SIGTERM) == -1 && errno != ESRCH) {
                perror("kill(pid_kierownika, SIGTERM)");
            }
        }
        zakoncz_kasy(&ipc);
    }

    while (pozostala_obsluga > 0) {
        odbierz_potomkow(0, pid_kierownika, pidy_kasjerow,
                         &kierownik_zyje, &zywi_kierowcy, &odebrani_kierowcy, &pozostala_obsluga);
        obsluz_stan_sygnalow(&ipc, pgid_sym, &obsluzono_term, &obsluzono_pozar,
                             &liczba_kierowcow, wygenerowani);
    }

    if (obsluzono_pozar) {
        /* Wszystkie procesy potomne juz zakonczyly dzialanie - odczyt bez ryzyka blokady */
        obsluzeni = ipc.stacja->obsluzeni_kierowcy;
        printf("[MAIN      ][PID=%d] Koniec symulacji (tryb=POZAR, godz=%02d:00). Wygenerowano: %d, obsluzeni: %d. Usuwam zasoby IPC.\n",
               (int)getpid(), ostatnia_godzina, wygenerowani, obsluzeni);
        fflush(stdout);
    } else {
        sem_opusc(ipc.sem_id, SEM_STAN);
        obsluzeni = ipc.stacja->obsluzeni_kierowcy;
        sem_podnies(ipc.sem_id, SEM_STAN);

        log_zdarzenie(ipc.sem_id, "MAIN",
                      "Koniec symulacji (tryb=%s, godz=%02d:00). Wygenerowano: %d, obsluzeni: %d. Usuwam zasoby IPC.",
                      zamykanie_term ? "SIGTERM" : "NORMALNY",
                      ostatnia_godzina, wygenerowani, obsluzeni);
    }

    ipc_usun(&ipc);
    return 0;
}
