#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>
#include "ipc.h"
#include "utils.h"

union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};

static key_t generuj_klucz(int proj_id) {
    key_t klucz = ftok(PLIK_KLUCZA_IPC, proj_id);
    if (klucz == (key_t)-1) {
        blad_systemowy("ftok");
    }
    return klucz;
}

static void ustaw_semafor(int sem_id, int nr, int wartosc) {
    union semun arg;
    arg.val = wartosc;
    if (semctl(sem_id, nr, SETVAL, arg) == -1) {
        blad_systemowy("semctl(SETVAL)");
    }
}

void ipc_utworz(ZasobyIPC *ipc, int max_kierowcow) {
    int fd;
    int i;
    key_t klucz_shm;
    key_t klucz_sem;
    key_t klucz_msg;

    ipc->shm_id = -1;
    ipc->sem_id = -1;
    ipc->msg_odp_id = -1;
    ipc->stacja = NULL;
    for (i = 0; i < LICZBA_KAS; i++) {
        ipc->msg_kasy_id[i] = -1;
    }

    /* Utworzenie pliku klucza z minimalnymi prawami 0600 */
    fd = open(PLIK_KLUCZA_IPC, O_CREAT | O_RDWR, IPC_UPRAWNIENIA);
    if (fd == -1) {
        blad_systemowy("open(PLIK_KLUCZA_IPC)");
    }
    if (close(fd) == -1) {
        blad_systemowy("close(PLIK_KLUCZA_IPC)");
    }

    klucz_shm = generuj_klucz(IPC_PROJ_SHM);
    klucz_sem = generuj_klucz(IPC_PROJ_SEM);

    ipc->shm_id = shmget(klucz_shm, sizeof(StanStacji), IPC_CREAT | IPC_UPRAWNIENIA);
    if (ipc->shm_id == -1) {
        blad_systemowy("shmget");
    }

    ipc->stacja = (StanStacji *)shmat(ipc->shm_id, NULL, 0);
    if (ipc->stacja == (void *)-1) {
        ipc->stacja = NULL;
        blad_systemowy("shmat");
    }
    memset(ipc->stacja, 0, sizeof(StanStacji));

    ipc->sem_id = semget(klucz_sem, SEM_LICZBA, IPC_CREAT | IPC_UPRAWNIENIA);
    if (ipc->sem_id == -1) {
        blad_systemowy("semget");
    }

    ustaw_semafor(ipc->sem_id, SEM_STAN, 1);
    ustaw_semafor(ipc->sem_id, SEM_LOG, 1);
    ustaw_semafor(ipc->sem_id, SEM_WJAZD, max_kierowcow);
    ustaw_semafor(ipc->sem_id, SEM_PARKING_PRIO, 0);
    ustaw_semafor(ipc->sem_id, SEM_PARKING_BISTRO, 0);

    for (i = 0; i < LICZBA_STANOWISK; i++) {
        ustaw_semafor(ipc->sem_id, SEM_MIEJSCE(i), 1);
        ustaw_semafor(ipc->sem_id, SEM_LICZNIK(i), 1);
    }

    /* Kolejki zadan dla poszczegolnych kas oraz wspolna kolejka odpowiedzi */
    for (i = 0; i < LICZBA_KAS; i++) {
        klucz_msg = generuj_klucz(IPC_PROJ_MSG_KASA_BAZA + i);
        ipc->msg_kasy_id[i] = msgget(klucz_msg, IPC_CREAT | IPC_UPRAWNIENIA);
        if (ipc->msg_kasy_id[i] == -1) {
            blad_systemowy("msgget(kasa)");
        }
    }

    klucz_msg = generuj_klucz(IPC_PROJ_MSG_ODP);
    ipc->msg_odp_id = msgget(klucz_msg, IPC_CREAT | IPC_UPRAWNIENIA);
    if (ipc->msg_odp_id == -1) {
        blad_systemowy("msgget(odp)");
    }
}

void ipc_dolacz(ZasobyIPC *ipc) {
    int i;
    key_t klucz_shm = generuj_klucz(IPC_PROJ_SHM);
    key_t klucz_sem = generuj_klucz(IPC_PROJ_SEM);
    key_t klucz_msg;

    ipc->shm_id = shmget(klucz_shm, sizeof(StanStacji), 0);
    if (ipc->shm_id == -1) {
        blad_systemowy("shmget(dolacz)");
    }

    ipc->stacja = (StanStacji *)shmat(ipc->shm_id, NULL, 0);
    if (ipc->stacja == (void *)-1) {
        ipc->stacja = NULL;
        blad_systemowy("shmat(dolacz)");
    }

    ipc->sem_id = semget(klucz_sem, SEM_LICZBA, 0);
    if (ipc->sem_id == -1) {
        blad_systemowy("semget(dolacz)");
    }

    for (i = 0; i < LICZBA_KAS; i++) {
        klucz_msg = generuj_klucz(IPC_PROJ_MSG_KASA_BAZA + i);
        ipc->msg_kasy_id[i] = msgget(klucz_msg, 0);
        if (ipc->msg_kasy_id[i] == -1) {
            blad_systemowy("msgget(dolacz kasa)");
        }
    }

    klucz_msg = generuj_klucz(IPC_PROJ_MSG_ODP);
    ipc->msg_odp_id = msgget(klucz_msg, 0);
    if (ipc->msg_odp_id == -1) {
        blad_systemowy("msgget(dolacz odp)");
    }
}

void ipc_odlacz(ZasobyIPC *ipc) {
    if (ipc->stacja != NULL) {
        if (shmdt(ipc->stacja) == -1) {
            blad_systemowy("shmdt");
        }
        ipc->stacja = NULL;
    }
}

void ipc_usun(ZasobyIPC *ipc) {
    int i;

    if (ipc->stacja != NULL) {
        if (shmdt(ipc->stacja) == -1) {
            perror("shmdt");
        }
        ipc->stacja = NULL;
    }

    if (ipc->shm_id != -1) {
        if (shmctl(ipc->shm_id, IPC_RMID, NULL) == -1) {
            perror("shmctl(IPC_RMID)");
        }
        ipc->shm_id = -1;
    }

    if (ipc->sem_id != -1) {
        if (semctl(ipc->sem_id, 0, IPC_RMID) == -1) {
            perror("semctl(IPC_RMID)");
        }
        ipc->sem_id = -1;
    }

    for (i = 0; i < LICZBA_KAS; i++) {
        if (ipc->msg_kasy_id[i] != -1) {
            if (msgctl(ipc->msg_kasy_id[i], IPC_RMID, NULL) == -1) {
                perror("msgctl(IPC_RMID kasa)");
            }
            ipc->msg_kasy_id[i] = -1;
        }
    }

    if (ipc->msg_odp_id != -1) {
        if (msgctl(ipc->msg_odp_id, IPC_RMID, NULL) == -1) {
            perror("msgctl(IPC_RMID odp)");
        }
        ipc->msg_odp_id = -1;
    }

    if (unlink(PLIK_KLUCZA_IPC) == -1 && errno != ENOENT) {
        perror("unlink(PLIK_KLUCZA_IPC)");
    }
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

void msg_wyslij(int msg_id, const void *komunikat, size_t rozmiar_danych) {
    while (msgsnd(msg_id, komunikat, rozmiar_danych, 0) == -1) {
        if (errno == EINTR) {
            continue;
        }
        blad_systemowy("msgsnd");
    }
}

void msg_odbierz(int msg_id, void *komunikat, size_t rozmiar_danych, long typ) {
    while (msgrcv(msg_id, komunikat, rozmiar_danych, typ, 0) == -1) {
        if (errno == EINTR) {
            continue;
        }
        blad_systemowy("msgrcv");
    }
}
