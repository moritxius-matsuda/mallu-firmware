# Fremder Code / Third-party code

- `driver/` (Teile von bk4819.c und weitere Treiberfunktionen) und `bsp/`: aus der offenen UV-K5-Firmware
  von DualTachyon, egzumer und F4HWN, **Apache License 2.0**.
- `external/CMSIS_5`: Arm CMSIS, **Apache License 2.0**.
- `external/printf`: printf von Marco Paland, **MIT License** (siehe `external/printf/LICENSE`).
- `dm1701/` (Git-Submodul): RadioFoundry, **MIT License**, Copyright (c) 2026 The RadioFoundry Authors
  (siehe `dm1701/LICENSE` und `dm1701/AUTHORS`). Die mallu-Erweiterungen dort: Copyright (c) 2026 DF5LC (mallu), MIT.
- OpenGD77: kein Code übernommen.
- F4HWN, AX.25 für UV-K1/K5 V3 (armel/uv-k1-k5v3-firmware-custom): kein Code übernommen; nur gelesen, ob es auf den
  K5 V1 passt (nein: der Empfang braucht den NF-Eingang am ADC, den nur V3/K1 haben).

Alles andere: mallu Firmware, DF5LC / OK8LC.
