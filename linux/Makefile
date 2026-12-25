CC = gcc
CFLAGS = -O2 -Wall $(shell pkg-config --cflags gtk+-3.0)
LIBS = $(shell pkg-config --libs gtk+-3.0) -lm

all: scsi-hasi

scsi-hasi: scsi_hasi_linux.c
	$(CC) $(CFLAGS) scsi_hasi_linux.c -o scsi-hasi $(LIBS)

install: scsi-hasi
	install -Dm755 scsi-hasi /usr/local/bin/scsi-hasi
	install -Dm644 scsi-hasi.png /usr/local/share/icons/hicolor/128x128/apps/scsi-hasi.png
	install -Dm644 scsi-hasi.desktop /usr/local/share/applications/scsi-hasi.desktop

clean:
	rm -f scsi-hasi
