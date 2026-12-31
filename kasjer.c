#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

static volatile sig_atomic_t g_pozar = 0;

/* Handler alarmu pozarowego - przerywa blokujace msgrcv i nanosleep */
static void obsluga_pozaru(int sig) {
    if (sig == SIGINT || sig == SIGQUIT) {
        g_pozar = 1;
    }
}

/* Rejestracja obslugi sygnalow pozarowych bez SA_RESTART */
static void zarejestruj_sygnaly(void) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_pozaru;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGINT)");
    }
    if (sigaction(SIGQUIT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGQUIT)");
    }
}

int main(int argc, char *argv[]) {
    ZasobyIPC ipc;
    KomunikatPlatnosci zadanie;
    KomunikatPotwierdzenia potwierdzenie;
    ZmianaKas zmiana;
    int id_kasy = 1;
    int indeks;
    int czynna;
    int bistro;
    int skala_ms;
    int obsluzeni = 0;
    int pozostalo_w_kolejce;
    int nadal_czynna;
    char rola[16];

    zarejestruj_sygnaly();

    if (argc >= 2) {
        id_kasy = wczytaj_int(argv[1], 1, LICZBA_KAS, "id_kasy");
    }
    indeks = id_kasy - 1;
    snprintf(rola, sizeof(rola), "KASJER %d", id_kasy);

    ipc_dolacz(&ipc);

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->kasy[indeks].pid_kasjera = getpid();
    czynna = ipc.stacja->kasy[indeks].czynna;
    bistro = ipc.stacja->kasy[indeks].strefa_bistro;
    skala_ms = ipc.stacja->skala_czasu_ms;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, rola,
                  "Start stanowiska (czynna=%d, bistro=%d).", czynna, bistro);

    /* Petla obslugi kolejki kasy z priorytetem VIP (mtype: 1=VIP, 2=zwykly, 3=koniec) */
    while (!g_pozar) {
        if (msg_odbierz_przerywalny(ipc.msg_kasy_id[indeks], &zadanie,
                                    sizeof(KomunikatPlatnosci) - sizeof(long),
                                    -MSG_TYP_KONIEC) == -1) {
            if (g_pozar || ipc.stacja->alarm_pozarowy) {
                break;
            }
            continue;
        }

        if (g_pozar || ipc.stacja->alarm_pozarowy || zadanie.mtype == MSG_TYP_KONIEC) {
            break;
        }

        log_zdarzenie(ipc.sem_id, rola,
                      "Obsluga PID=%d (paliwo=%s, vip=%d, bistro=%d, tylko_zakupy=%d).",
                      (int)zadanie.pid_kierowcy, nazwa_paliwa(zadanie.paliwo),
                      zadanie.vip, zadanie.bistro, zadanie.tylko_zakupy);

        if (spij_ms_przerywalne((skala_ms * (zadanie.bistro ? 65 : 40) + 99) / 100,
                                &g_pozar) == -1) {
            break;
        }
        if (g_pozar || ipc.stacja->alarm_pozarowy) {
            break;
        }

        sem_opusc(ipc.sem_id, SEM_STAN);
        if (ipc.stacja->kasy[indeks].dlugosc_kolejki > 0) {
            ipc.stacja->kasy[indeks].dlugosc_kolejki--;
        }
        pozostalo_w_kolejce = ipc.stacja->kasy[indeks].dlugosc_kolejki;
        nadal_czynna = ipc.stacja->kasy[indeks].czynna;
        if (zadanie.nr_stanowiska >= 0 && zadanie.nr_stanowiska < LICZBA_STANOWISK) {
            ipc.stacja->stanowiska[zadanie.nr_stanowiska].licznik_zero = 1;
        }
        sem_podnies(ipc.sem_id, SEM_STAN);

        /* Zwolnienie blokady licznika 0.00 dla kolejnego kierowcy na stanowisku */
        if (zadanie.nr_stanowiska >= 0 && zadanie.nr_stanowiska < LICZBA_STANOWISK) {
            sem_podnies(ipc.sem_id, SEM_LICZNIK(zadanie.nr_stanowiska));
        }

        memset(&potwierdzenie, 0, sizeof(potwierdzenie));
        potwierdzenie.mtype = (long)zadanie.pid_kierowcy;
        potwierdzenie.id_kasy = id_kasy;
        potwierdzenie.status = 1;

        if (msg_wyslij_przerywalny(ipc.msg_odp_id, &potwierdzenie,
                                   sizeof(KomunikatPotwierdzenia) - sizeof(long)) == -1) {
            if (g_pozar || ipc.stacja->alarm_pozarowy) {
                break;
            }
        }

        obsluzeni++;
        if (zadanie.nr_stanowiska >= 0) {
            log_zdarzenie(ipc.sem_id, rola,
                          "Rozliczono PID=%d - wyzerowano licznik 0.00 stanowiska %d.",
                          (int)zadanie.pid_kierowcy, zadanie.nr_stanowiska + 1);
        } else {
            log_zdarzenie(ipc.sem_id, rola,
                          "Rozliczono PID=%d (tylko bistro).",
                          (int)zadanie.pid_kierowcy);
        }

        /* Sprawdzenie warunku zamkniecia nadmiarowej kasy (K/(N-1)<5) lub minimum godzinowego */
        if (ipc_skaluj_kasy(&ipc, 0, 1, &zmiana)) {
            if (zmiana.zamknieta_kasa > 0) {
                log_zdarzenie(ipc.sem_id, rola,
                              "Warunek K/(N-1)<5 - zamykanie kasy %d po obsluzeniu kolejki (K=%d, N=%d, godz=%02d:00).",
                              zmiana.zamknieta_kasa, zmiana.suma_kolejek,
                              zmiana.czynne_kasy, zmiana.godzina);
                if (zmiana.zamknieta_kasa == id_kasy) {
                    nadal_czynna = 0;
                }
            } else if (zmiana.otwarta_kasa > 0) {
                log_zdarzenie(ipc.sem_id, rola,
                              "Minimum godzinowe (%02d:00) - otwarto kase %d (K=%d, N=%d).",
                              zmiana.godzina, zmiana.otwarta_kasa,
                              zmiana.suma_kolejek, zmiana.czynne_kasy);
            }
        }

        if (!nadal_czynna && pozostalo_w_kolejce == 0) {
            log_zdarzenie(ipc.sem_id, rola,
                          "Obsluzono cala kolejke - kasa zamknieta (czeka na otwarcie).");
        }
    }

    if (g_pozar || ipc.stacja->alarm_pozarowy) {
        log_zdarzenie(ipc.sem_id, rola,
                      "ALARM POZAROWY - przerwanie pracy kasy i ewakuacja (obsluzono=%d).",
                      obsluzeni);
    } else {
        log_zdarzenie(ipc.sem_id, rola, "Koniec pracy (obsluzono=%d).", obsluzeni);
    }

    ipc_odlacz(&ipc);
    return 0;
}
