#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

static volatile sig_atomic_t g_zamknij_st = 0;
static volatile sig_atomic_t g_otworz_st = 0;
static volatile sig_atomic_t g_zamknij_stacje = 0;
static volatile sig_atomic_t g_pozar = 0;

/* Obsluga 4 sygnalow sterujacych kierownika */
static void obsluga_sygnalu(int sig) {
    if (sig == SIGUSR1) {
        g_zamknij_st = 1;
    } else if (sig == SIGUSR2) {
        g_otworz_st = 1;
    } else if (sig == SIGTERM) {
        g_zamknij_stacje = 1;
    } else if (sig == SIGINT || sig == SIGQUIT) {
        g_pozar = 1;
    }
}

/* Rejestracja sygnalow sterujacych i zablokowanie ich przed petla sigsuspend */
static void zarejestruj_sygnaly(sigset_t *stara_maska) {
    struct sigaction sa;
    sigset_t maska_ster;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluga_sygnalu;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGUSR1, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGUSR1)");
    }
    if (sigaction(SIGUSR2, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGUSR2)");
    }
    if (sigaction(SIGTERM, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGTERM)");
    }
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGINT)");
    }
    if (sigaction(SIGQUIT, &sa, NULL) == -1) {
        blad_systemowy("sigaction(SIGQUIT)");
    }

    sigemptyset(&maska_ster);
    sigaddset(&maska_ster, SIGUSR1);
    sigaddset(&maska_ster, SIGUSR2);
    sigaddset(&maska_ster, SIGTERM);
    sigaddset(&maska_ster, SIGINT);
    sigaddset(&maska_ster, SIGQUIT);

    if (sigprocmask(SIG_BLOCK, &maska_ster, stara_maska) == -1) {
        blad_systemowy("sigprocmask(SIG_BLOCK)");
    }
}

/* Powiadomienie kierowcow w grupie symulacji o zmianie stanu stanowisk (SIGALRM) */
static void powiadom_grupe_stanowisk(pid_t pgid_sym, pid_t pid_main) {
    if (pgid_sym > 0 && pgid_sym == pid_main) {
        if (kill(-pgid_sym, SIGALRM) == -1 && errno != ESRCH) {
            perror("kill(-pgid, SIGALRM)");
        }
    }
}

/* Zamkniecie wybranego (lub pierwszego otwartego) stanowiska */
static void obsluz_zamkniecie_stanowiska(ZasobyIPC *ipc) {
    int idx = -1;
    int i;
    int domyslny;
    pid_t pgid_sym;
    pid_t pid_main;

    sem_opusc(ipc->sem_id, SEM_STAN);
    domyslny = ipc->stacja->sygnal_stanowisko - 1;
    if (domyslny >= 0 && domyslny < LICZBA_STANOWISK &&
        ipc->stacja->stanowiska[domyslny].otwarte) {
        idx = domyslny;
    } else {
        for (i = 0; i < LICZBA_STANOWISK; i++) {
            if (ipc->stacja->stanowiska[i].otwarte) {
                idx = i;
                break;
            }
        }
    }

    pgid_sym = ipc->stacja->pgid_symulacji;
    pid_main = ipc->stacja->pid_main;

    if (idx != -1) {
        ipc->stacja->stanowiska[idx].otwarte = 0;
        ipc->stacja->sygnal_stanowisko = idx + 1;
    }
    sem_podnies(ipc->sem_id, SEM_STAN);

    if (idx != -1) {
        log_zdarzenie(ipc->sem_id, "KIEROWNIK",
                      "SYGNAL 1 (SIGUSR1) - zamknieto stanowisko %d (obecny konczy, kolejka przekierowana).",
                      idx + 1);
        powiadom_grupe_stanowisk(pgid_sym, pid_main);
    } else {
        log_zdarzenie(ipc->sem_id, "KIEROWNIK",
                      "SYGNAL 1 (SIGUSR1) - wszystkie stanowiska sa juz zamkniete.");
    }
}

/* Ponowne otwarcie ostatnio zamknietego (lub pierwszego zamknietego) stanowiska */
static void obsluz_otwarcie_stanowiska(ZasobyIPC *ipc) {
    int idx = -1;
    int i;
    int domyslny;
    pid_t pgid_sym;
    pid_t pid_main;

    sem_opusc(ipc->sem_id, SEM_STAN);
    domyslny = ipc->stacja->sygnal_stanowisko - 1;
    if (domyslny >= 0 && domyslny < LICZBA_STANOWISK &&
        !ipc->stacja->stanowiska[domyslny].otwarte) {
        idx = domyslny;
    } else {
        for (i = 0; i < LICZBA_STANOWISK; i++) {
            if (!ipc->stacja->stanowiska[i].otwarte) {
                idx = i;
                break;
            }
        }
    }

    pgid_sym = ipc->stacja->pgid_symulacji;
    pid_main = ipc->stacja->pid_main;

    if (idx != -1) {
        ipc->stacja->stanowiska[idx].otwarte = 1;
        ipc->stacja->sygnal_stanowisko = idx + 1;
    }
    sem_podnies(ipc->sem_id, SEM_STAN);

    if (idx != -1) {
        log_zdarzenie(ipc->sem_id, "KIEROWNIK",
                      "SYGNAL 2 (SIGUSR2) - ponownie otwarto stanowisko %d.", idx + 1);
        powiadom_grupe_stanowisk(pgid_sym, pid_main);
    } else {
        log_zdarzenie(ipc->sem_id, "KIEROWNIK",
                      "SYGNAL 2 (SIGUSR2) - wszystkie stanowiska sa juz otwarte.");
    }
}

int main(void) {
    ZasobyIPC ipc;
    sigset_t stara_maska;
    int godzina;

    zarejestruj_sygnaly(&stara_maska);
    ipc_dolacz(&ipc);

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->pid_kierownika = getpid();
    godzina = ipc.stacja->godzina_symulacji;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "KIEROWNIK",
                  "Zarejestrowano kierownika (godzina=%02d:00). Oczekiwanie na sygnaly.", godzina);

    /* Petla blokujacego oczekiwania na sygnaly (bez wyscigow i busy waiting) */
    while (1) {
        while (!g_pozar && !g_zamknij_st && !g_otworz_st && !g_zamknij_stacje) {
            sigsuspend(&stara_maska);
        }

        if (g_pozar) {
            int byl_pozar;
            pid_t pid_main;

            sem_opusc(ipc.sem_id, SEM_STAN);
            byl_pozar = ipc.stacja->alarm_pozarowy;
            ipc.stacja->alarm_pozarowy = 1;
            ipc.stacja->stacja_otwarta = 0;
            pid_main = ipc.stacja->pid_main;
            sem_podnies(ipc.sem_id, SEM_STAN);

            log_zdarzenie(ipc.sem_id, "KIEROWNIK",
                          "SYGNAL 4 (POZAR) - ewakuacja stacji!");

            if (!byl_pozar && pid_main > 0) {
                if (kill(pid_main, SIGINT) == -1 && errno != ESRCH) {
                    perror("kill(pid_main, SIGINT)");
                }
            }
            break;
        }

        if (g_zamknij_st) {
            g_zamknij_st = 0;
            obsluz_zamkniecie_stanowiska(&ipc);
        }

        if (g_otworz_st) {
            g_otworz_st = 0;
            obsluz_otwarcie_stanowiska(&ipc);
        }

        if (g_zamknij_stacje) {
            int byla_otwarta;
            pid_t pid_main;

            g_zamknij_stacje = 0;

            sem_opusc(ipc.sem_id, SEM_STAN);
            byla_otwarta = ipc.stacja->stacja_otwarta;
            ipc.stacja->stacja_otwarta = 0;
            pid_main = ipc.stacja->pid_main;
            sem_podnies(ipc.sem_id, SEM_STAN);

            if (byla_otwarta) {
                log_zdarzenie(ipc.sem_id, "KIEROWNIK",
                              "SYGNAL 3 (SIGTERM) - zamknieto wjazd na stacje.");
                if (pid_main > 0) {
                    if (kill(pid_main, SIGTERM) == -1 && errno != ESRCH) {
                        perror("kill(pid_main, SIGTERM)");
                    }
                }
            } else {
                break;
            }
        }
    }

    log_zdarzenie(ipc.sem_id, "KIEROWNIK", "Zakonczono zmiane.");
    ipc_odlacz(&ipc);
    return 0;
}
