#!/usr/bin/env python3
"""
metrik_ozet.py - Deney çıktılarından rapor tablosu ve grafikleri üretir

Kullanım:  python3 araclar/metrik_ozet.py [ciktilar_klasoru]
           (veya: make ozet)

ciktilar/deney1.txt ... deney5.txt dosyalarının sonundaki
"PERFORMANS ÖLÇÜMLERİ" bloğunu okur ve şunları üretir:
  ciktilar/ozet.csv           -> Excel / Google Sheets'e aktarılabilir tablo
  ciktilar/ozet.md            -> rapora kopyalanabilir tablo
  ciktilar/grafik_*.svg       -> deneyleri karşılaştıran çubuk grafikler

Ek kütüphane gerektirmez (sadece Python standart kütüphanesi).
"""
import csv
import math
import os
import re
import shutil
import subprocess
import sys

DENEY_ADLARI = {
    1: "Deney 1: Düşük yük",
    2: "Deney 2: Yüksek yük",
    3: "Deney 3: Kilitlenme",
    4: "Deney 4: Darboğaz",
    5: "Deney 5: Döngüsel bağımlılık",
}

# metrics.c'nin bastığı satırlar -> (alan adı, düzenli ifade)
DESENLER = [
    ("sure_sn",          r"Çalışma süresi\s*:\s*([\d.]+)"),
    ("uretilen",         r"Toplam üretilen\s*:\s*(\d+)"),
    ("tuketilen",        r"Toplam tüketilen\s*:\s*(\d+)"),
    ("verim",            r"Verim\s*:\s*([\d.]+)"),
    ("ort_bekleme_ms",   r"Ortalama bekleme süresi\s*:\s*([\d.]+)"),
    ("bekleme_yuzde",    r"Bekleme oranı\s*:\s*%([\d.]+)"),
    ("ort_bloke_ms",     r"Ortalama bloke süresi\s*:\s*([\d.]+)"),
    ("kilitlenme",       r"Kilitlenme sayısı\s*:\s*(\d+)"),
    ("kilitlenme_dk",    r"Kilitlenme sayısı\s*:.*\(([\d.]+) / dk\)"),
    ("cpu_yuzde",        r"CPU kullanımı\s*:\s*%([\d.]+)"),
]

SUTUNLAR = [
    ("Deney", "ad"),
    ("Süre (sn)", "sure_sn"),
    ("Üretilen", "uretilen"),
    ("Tüketilen", "tuketilen"),
    ("Verim (öğe/sn)", "verim"),
    ("Ort. bekleme (ms)", "ort_bekleme_ms"),
    ("Bekleme oranı (%)", "bekleme_yuzde"),
    ("Ort. bloke (ms)", "ort_bloke_ms"),
    ("Kilitlenme", "kilitlenme"),
    ("Kilitlenme/dk", "kilitlenme_dk"),
    ("CPU (%)", "cpu_yuzde"),
    ("Düzgün kapandı", "duzgun"),
]


def son_kisim(yol, bayt=16384):
    """Dosyanın sadece son kısmını okur; log dosyaları çok büyük olabilir."""
    with open(yol, "rb") as f:
        f.seek(0, os.SEEK_END)
        f.seek(max(0, f.tell() - bayt))
        return f.read().decode("utf-8", errors="replace")


def deney_oku(yol):
    metin = son_kisim(yol)
    if "PERFORMANS ÖLÇÜMLERİ" not in metin:
        return None
    sonuc = {}
    for alan, desen in DESENLER:
        m = re.search(desen, metin)
        sonuc[alan] = float(m.group(1)) if m else None
    sonuc["duzgun"] = "evet" if "düzgünce sonlandı" in metin else "hayır (takılan thread var)"
    return sonuc


def bicimle(deger):
    if deger is None:
        return "-"
    if isinstance(deger, str):
        return deger
    if deger == int(deger):
        return f"{deger:.0f}"
    return f"{deger:.3g}" if abs(deger) < 1 else f"{deger:.2f}"  # mikro saniyeler kaybolmasın


# --- Grafik görünümü (sade, rapora uygun; tek seri olduğu için tek renk, legend yok) ---
RENK_CUBUK = "#257de0"   # renk körlüğü / kontrast kontrolünden geçmiş mavi
MUREKKEP = "#191919"     # ana yazı
IKINCIL = "#666666"      # eksen ve alt başlık yazısı
IZGARA = "#e7e7e7"       # kılavuz çizgileri (ince, düz)
EKSEN = "#c2c2c2"        # sıfır çizgisi
YAZI_TIPI = "Helvetica, Arial, sans-serif"


def yuvarlak_ust_sinir(deger):
    """Eksen için 1-2-2.5-5 x 10^k biçiminde temiz bir üst sınır seçer."""
    if deger <= 0:
        return 1.0
    us = math.floor(math.log10(deger))
    for carpan in (1, 2, 2.5, 5, 10):
        aday = carpan * 10 ** us
        if aday >= deger:
            return aday
    return 10 ** (us + 1)


def eksen_yazisi(deger):
    """Eksen değerlerini gereksiz ondalık olmadan yazar."""
    if deger == int(deger):
        return f"{int(deger):,}".replace(",", ".")
    return f"{deger:.3g}".replace(".", ",")


def deger_yazisi(deger):
    """Çubuk ucundaki değer: Türkçe ondalık virgül, en fazla 3 anlamlı basamak."""
    if deger is None:
        return "-"
    if deger == int(deger):
        return f"{int(deger):,}".replace(",", ".")
    metin = f"{deger:.1f}" if abs(deger) >= 10 else f"{deger:.3g}"
    return metin.replace(".", ",")


def svg_cubuk(baslik, birim, etiketler, degerler, yol):
    """Yatay çubuk grafik (SVG). Deney adları solda, değer çubuğun ucunda."""
    gen = 680
    sol = 220                 # deney adları için alan
    sag = 64                  # çubuk ucundaki değer yazısı için boşluk
    ust = 58                  # başlık + alt başlık
    satir = 36                # her deney için satır yüksekliği
    kalinlik = 18             # çubuk kalınlığı (ince)
    alt = 34                  # x ekseni yazıları
    cizim_gen = gen - sol - sag
    yuk = ust + satir * len(degerler) + alt

    sayilar = [d for d in degerler if d is not None]
    ust_sinir = yuvarlak_ust_sinir(max(sayilar) if sayilar else 0)
    olcek = cizim_gen / ust_sinir

    p = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{gen}" height="{yuk}" '
         f'viewBox="0 0 {gen} {yuk}" font-family="{YAZI_TIPI}" font-size="13">',
         f'<rect width="{gen}" height="{yuk}" fill="#ffffff"/>',
         f'<text x="16" y="24" font-size="15" fill="{MUREKKEP}">{baslik}</text>',
         f'<text x="16" y="43" font-size="12" fill="{IKINCIL}">{birim}</text>']

    # dikey kılavuz çizgileri ve x ekseni değerleri (0 dahil 5 çizgi)
    taban_y = ust + satir * len(degerler)
    for i in range(5):
        deger = ust_sinir * i / 4
        x = sol + deger * olcek
        renk = EKSEN if i == 0 else IZGARA
        p.append(f'<line x1="{x:.1f}" y1="{ust - 6}" x2="{x:.1f}" y2="{taban_y}" stroke="{renk}" stroke-width="1"/>')
        p.append(f'<text x="{x:.1f}" y="{taban_y + 20}" text-anchor="middle" font-size="11" '
                 f'fill="{IKINCIL}">{eksen_yazisi(deger)}</text>')

    # çubuklar: sıfır tarafı düz, uç tarafı 4px yuvarlatılmış
    for i, (etiket, deger) in enumerate(zip(etiketler, degerler)):
        orta = ust + satir * i + satir / 2
        p.append(f'<text x="{sol - 12}" y="{orta + 4.5:.1f}" text-anchor="end" fill="{MUREKKEP}">{etiket}</text>')
        uzunluk = (deger or 0) * olcek
        y = orta - kalinlik / 2
        if uzunluk > 0:
            r = min(4, uzunluk / 2)
            x0, x1 = sol, sol + uzunluk
            yol_d = (f"M{x0:.1f},{y:.1f} H{x1 - r:.1f} Q{x1:.1f},{y:.1f} {x1:.1f},{y + r:.1f} "
                     f"V{y + kalinlik - r:.1f} Q{x1:.1f},{y + kalinlik:.1f} {x1 - r:.1f},{y + kalinlik:.1f} "
                     f"H{x0:.1f} Z")
            p.append(f'<path d="{yol_d}" fill="{RENK_CUBUK}"/>')
        p.append(f'<text x="{sol + uzunluk + 8:.1f}" y="{orta + 4.5:.1f}" fill="{MUREKKEP}">{deger_yazisi(deger)}</text>')

    p.append("</svg>")
    with open(yol, "w", encoding="utf-8") as f:
        f.write("\n".join(p))

    # Word / Google Docs için PNG (rsvg-convert varsa, 2x çözünürlük)
    if shutil.which("rsvg-convert"):
        subprocess.run(["rsvg-convert", "-z", "2", "-o", yol[:-4] + ".png", yol], check=False)


def main():
    klasor = sys.argv[1] if len(sys.argv) > 1 else "ciktilar"
    satirlar = []
    for no in range(1, 6):
        yol = os.path.join(klasor, f"deney{no}.txt")
        if not os.path.exists(yol):
            print(f"[UYARI] {yol} bulunamadı, atlandı")
            continue
        sonuc = deney_oku(yol)
        if sonuc is None:
            print(f"[UYARI] {yol} içinde performans tablosu yok (program yarıda mı kesildi?)")
            continue
        sonuc["no"] = no
        sonuc["ad"] = DENEY_ADLARI[no]
        satirlar.append(sonuc)

    if not satirlar:
        print("Hiç deney sonucu bulunamadı. Önce 'make deneyler' çalıştırın.")
        return 1

    # CSV
    with open(os.path.join(klasor, "ozet.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow([b for b, _ in SUTUNLAR])
        for s in satirlar:
            w.writerow([bicimle(s[a]) for _, a in SUTUNLAR])

    # Markdown tablo
    md = ["| " + " | ".join(b for b, _ in SUTUNLAR) + " |",
          "|" + "---|" * len(SUTUNLAR)]
    for s in satirlar:
        md.append("| " + " | ".join(bicimle(s[a]) for _, a in SUTUNLAR) + " |")
    with open(os.path.join(klasor, "ozet.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(md) + "\n")
    print("\n".join(md))

    # Grafikler
    # "Deney 1: Düşük yük" -> "Deney 1 · Düşük yük"
    etiketler = [s["ad"].replace(":", " ·") for s in satirlar]
    grafikler = [
        ("verim", "Verim", "Saniyede tüketilen öğe sayısı", "verim"),
        ("bekleme", "Tampon bekleme oranı",
         "Tampon dolu/boş beklemesinin çalışma süresine oranı (%), thread ortalaması", "bekleme_yuzde"),
        ("bloke", "Ortalama bloke olma süresi", "Kilit alma işlemi başına milisaniye", "ort_bloke_ms"),
    ]
    for dosya, baslik, birim, alan in grafikler:
        svg_cubuk(baslik, birim, etiketler, [s[alan] for s in satirlar],
                  os.path.join(klasor, f"grafik_{dosya}.svg"))
    print(f"\n{klasor}/ozet.csv, ozet.md ve {len(grafikler)} grafik (grafik_*.svg) oluşturuldu.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
