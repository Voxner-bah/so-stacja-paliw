#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>
#include "ipc.h"
#include "utils.h"

union semun {
};

static key_t generuj_klucz(int proj_id) {
	return NULL;
}

static void ustaw_semafor(int sem_id, int nr, int wartosc) {
	return;
}

void ipc_utworz(ZasobyIPC *ipc, int max_kierowcow) {
  	return;
}

void ipc_dolacz(ZasobyIPC *ipc) {
return;
}

void ipc_odlacz(ZasobyIPC *ipc) {
return;
}

void ipc_usun(ZasobyIPC *ipc) {
return;
}

void sem_opusc(int sem_id, int nr_semafora) {
    struct sembuf op;
    op.sem_num = (unsigned short)nr_semafora;
    op.sem_op = -1;
    op.sem_flg = 0;

    while (semop(sem_id, &op, 1) == -1) {
        if (errno == EINTR) {
            continue;
        }
        blad_systemowy("semop(P)");
    }
}

void sem_podnies(int sem_id, int nr_semafora) {
    struct sembuf op;
    op.sem_num = (unsigned short)nr_semafora;
    op.sem_op = 1;
    op.sem_flg = 0;

    while (semop(sem_id, &op, 1) == -1) {
        if (errno == EINTR) {
            continue;
        }
        blad_systemowy("semop(V)");
    }
}
