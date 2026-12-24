| Deney | Süre (sn) | Üretilen | Tüketilen | Verim (öğe/sn) | Ort. bekleme (ms) | Bekleme oranı (%) | Ort. bloke (ms) | Kilitlenme | Kilitlenme/dk | CPU (%) | Düzgün kapandı |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Deney 1: Düşük yük | 60.21 | 10082 | 10080 | 167.41 | 0.075 | 0.1 | 0.0003 | 0 | 0 | 0.8 | evet |
| Deney 2: Yüksek yük | 60.11 | 51619 | 51612 | 858.66 | 0.212 | 0.1 | 0.0068 | 0 | 0 | 3.70 | evet |
| Deney 3: Kilitlenme | 60 | 8 | 7 | 0.11 | 29993.99 | 21.40 | 0.0001 | 1 | 0.96 | 0 | hayır (takılan thread var) |
| Deney 4: Darboğaz | 60.19 | 4475 | 4475 | 74.35 | 122.24 | 64.90 | 0.0071 | 0 | 0 | 0.7 | evet |
| Deney 5: Döngüsel bağımlılık | 60.15 | 3483 | 3483 | 57.90 | 160.89 | 77.30 | 0.0011 | 0 | 0 | 0.6 | evet |
