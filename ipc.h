#ifndef IPC_H
#define IPC_H

#include "common.h"

/* Uchwyty zasobow IPC procesu */
typedef struct {
    int shm_id;
    int sem_id;
    StanStacji *stacja;
} ZasobyIPC;

/* Tworzenie i usuwanie zasobow IPC */
void ipc_utworz(ZasobyIPC *ipc, int max_kierowcow);
void ipc_usun(ZasobyIPC *ipc);

/* Dolaczanie i odlaczanie zasobow IPC */
void ipc_dolacz(ZasobyIPC *ipc);
void ipc_odlacz(ZasobyIPC *ipc);

/* Operacje P i V na semaforach */
void sem_opusc(int sem_id, int nr_semafora);
void sem_podnies(int sem_id, int nr_semafora);

#endif
