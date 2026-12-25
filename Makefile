# İşletim Sistemleri Dönem Projesi - Makefile
#
#   make            programı derler (./proje)
#   make clean      derleme çıktılarını siler
#   make deneyler   5 deneyi 60'ar sn çalıştırır, çıktıları ciktilar/ altına yazar (~5 dk)
#   make ozet       deney çıktılarından tablo ve grafikleri üretir
#   make zip        SABIS'e yüklenecek Grup27.zip dosyasını hazırlar

CC      = gcc
CFLAGS  = -Wall -Wextra -std=c11 -D_DEFAULT_SOURCE -O2 -pthread -Isrc
LDFLAGS = -pthread

TARGET  = proje
SRC     = $(wildcard src/*.c src/common/*.c)
OBJ     = $(SRC:.c=.o)
HDR     = $(wildcard src/*.h src/common/*.h)

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS)

# Başlık dosyalarından biri değişirse ilgili nesneler yeniden derlenir
%.o: %.c $(HDR)
	$(CC) $(CFLAGS) -c $< -o $@

deneyler: $(TARGET)
	@mkdir -p ciktilar
	@for i in 1 2 3 4 5; do \
		echo ">>> Deney $$i çalışıyor (60 sn)..."; \
		./$(TARGET) configs/deney$$i.txt 2>&1 | tee ciktilar/deney$$i.txt > /dev/null; \
		tail -n 12 ciktilar/deney$$i.txt; \
	done
	@python3 araclar/metrik_ozet.py ciktilar

ozet:
	python3 araclar/metrik_ozet.py ciktilar

ZIP = Grup27.zip
zip: clean
	@test -f docs/REPORT.pdf || (echo "HATA: docs/REPORT.pdf yok" && exit 1)
	@test -f ciktilar/deney1.txt || (echo "HATA: ciktilar/ boş, önce 'make deneyler' çalıştırın" && exit 1)
	rm -f $(ZIP)
	zip -r $(ZIP) Makefile README.md src configs docs/REPORT.pdf ciktilar araclar -x '*.o' -x '*.DS_Store'
	@unzip -l $(ZIP) | tail -n 1

clean:
	rm -f $(OBJ) $(TARGET)

.PHONY: all deneyler ozet zip clean
