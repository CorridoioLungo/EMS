# EMS firmware – Kincony KC868-A6 (ESP-IDF v6.1)

```powershell
. C:\esp\esp-idf\export.ps1
idf.py build
idf.py -p COM6 -b 230400 flash
```

- English: modules, build, HTTP API, MQTT → [docs/en/FIRMWARE.md](../docs/en/FIRMWARE.md)
- Italiano: moduli, compilazione, API HTTP, MQTT → [docs/it/FIRMWARE.md](../docs/it/FIRMWARE.md)

`main/secrets.h` is optional and ignored by git (template: `main/secrets.example.h`).
*`main/secrets.h` è facoltativo e ignorato da git (modello: `main/secrets.example.h`).*
