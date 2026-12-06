CC = gcc
CFLAGS = -Wall -Wextra -std=gnu99

OBJS = utils.o ipc.o logger.o
TARGETS = main kierownik kasjer kierowca

all: $(TARGETS)

utils.o: utils.c utils.h common.h
	$(CC) $(CFLAGS) -c utils.c -o utils.o

ipc.o: ipc.c ipc.h utils.h common.h
	$(CC) $(CFLAGS) -c ipc.c -o ipc.o

logger.o: logger.c logger.h ipc.h utils.h common.h
	$(CC) $(CFLAGS) -c logger.c -o logger.o

main: main.c $(OBJS) common.h utils.h ipc.h logger.h
	$(CC) $(CFLAGS) main.c $(OBJS) -o main

kierownik: kierownik.c $(OBJS) common.h utils.h ipc.h logger.h
	$(CC) $(CFLAGS) kierownik.c $(OBJS) -o kierownik

kasjer: kasjer.c $(OBJS) common.h utils.h ipc.h logger.h
	$(CC) $(CFLAGS) kasjer.c $(OBJS) -o kasjer

kierowca: kierowca.c $(OBJS) common.h utils.h ipc.h logger.h
	$(CC) $(CFLAGS) kierowca.c $(OBJS) -o kierowca

clean:
	rm -f $(TARGETS) *.o stacja.key symulacja.log
