#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
#include "ipc.h"
#include "logger.h"
#include "utils.h"

#define KOLOR_RESET  "\033[0m"
#define KOLOR_MAIN   "\033[1;36m"
#define KOLOR_KIER   "\033[1;33m"
#define KOLOR_KASJER "\033[1;32m"
#define KOLOR_AUTO   "\033[0;37m"

static const char *wybierz_kolor(const char *rola) {
    if (strcmp(rola, "MAIN") == 0) return KOLOR_MAIN;
    if (strcmp(rola, "KIEROWNIK") == 0) return KOLOR_KIER;
    if (strncmp(rola, "KASJER", 6) == 0) return KOLOR_KASJER;
    return KOLOR_AUTO;
}

void log_inicjalizuj(void) {
    int fd = open(PLIK_LOGU, O_CREAT | O_WRONLY | O_TRUNC, IPC_UPRAWNIENIA);
    if (fd == -1) {
        blad_systemowy("open(PLIK_LOGU)");
    }
    if (close(fd) == -1) {
        blad_systemowy("close(PLIK_LOGU)");
    }
}

void log_zdarzenie(int sem_id, const char *rola, const char *format, ...) {
    char tresc[512];
    char linia[640];
    char czas_str[16];
    time_t teraz;
    struct tm tm_buf;
    va_list args;
    int dlugosc;
    int fd;

    va_start(args, format);
    vsnprintf(tresc, sizeof(tresc), format, args);
    va_end(args);

    teraz = time(NULL);
    localtime_r(&teraz, &tm_buf);
    strftime(czas_str, sizeof(czas_str), "%H:%M:%S", &tm_buf);

    dlugosc = snprintf(linia, sizeof(linia), "[%s][%-10s][PID=%d] %s\n",
                       czas_str, rola, (int)getpid(), tresc);
    if (dlugosc < 0) {
        return;
    }
    if ((size_t)dlugosc >= sizeof(linia)) {
        dlugosc = (int)(sizeof(linia) - 1);
        linia[dlugosc - 1] = '\n';
    }

    sem_opusc(sem_id, SEM_LOG);

    printf("%s%s%s", wybierz_kolor(rola), linia, KOLOR_RESET);
    fflush(stdout);

    fd = open(PLIK_LOGU, O_CREAT | O_WRONLY | O_APPEND, IPC_UPRAWNIENIA);
    if (fd != -1) {
        if (write(fd, linia, (size_t)dlugosc) == -1) {
            perror("write(PLIK_LOGU)");
        }
        if (close(fd) == -1) {
            perror("close(PLIK_LOGU)");
        }
    } else {
        perror("open(PLIK_LOGU)");
    }

    sem_podnies(sem_id, SEM_LOG);
}
