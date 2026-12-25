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
static volatile sig_atomic_t g_nr_st_usr1 = 0;
static volatile sig_atomic_t g_nr_st_usr2 = 0;
static volatile sig_atomic_t g_zamknij_stacje = 0;
static volatile sig_atomic_t g_pozar = 0;
/* Wybor stanowiska do zamkniecia (1..LICZBA_STANOWISK) i ustawienie otwarte=0 */
static void obsluz_zamkniecie_stanowiska(ZasobyIPC *ipc, int zadany_nr) {
    int idx = -1;
    int i;
    pid_t pgid_sym;
    pid_t pid_main;

    sem_opusc(ipc->sem_id, SEM_STAN);
    if (zadany_nr >= 1 && zadany_nr <= LICZBA_STANOWISK) {
        idx = zadany_nr - 1;
    } else {
        int domyslny = ipc->stacja->sygnal_stanowisko - 1;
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

int main(void) {
    ZasobyIPC ipc;
    int godzina;

    ipc_dolacz(&ipc);

    sem_opusc(ipc.sem_id, SEM_STAN);
    ipc.stacja->pid_kierownika = getpid();
    godzina = ipc.stacja->godzina_symulacji;
    sem_podnies(ipc.sem_id, SEM_STAN);

    log_zdarzenie(ipc.sem_id, "KIEROWNIK",
                  "Zarejestrowano kierownika (godzina=%02d:00).", godzina);

    /* Miejsce na obsluge sterowania i sygnalow */
    usleep(120000);

    log_zdarzenie(ipc.sem_id, "KIEROWNIK", "Zakonczono zmiane.");
    ipc_odlacz(&ipc);
    return 0;
}
