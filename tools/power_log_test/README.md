# power_log_test

Tests on a PC for the outage history of the firmware
([`power_log.c`](../../firmware/main/power_log.c), [`ds1307.c`](../../firmware/main/ds1307.c)).
*Test sul PC dello storico dei blackout del firmware.*

- `test_power_log.c`: pure logic — dates 2024–2099 against `gmtime`, BCD, 12/24-hour mode,
  heartbeat CRC, every boot decision, text formats.
- `sim_power_log.c` + `stub/`: several boots and outages with a fake clock, NVS, DS1307 and SNTP.
  Scenarios: no coin cell, no internet, software restart, with coin cell, coin cell going flat,
  DS1307 missing, reset button without coin cell, flash wear in 24 h.

Run from this folder / dalla cartella `tools/power_log_test`.

Linux / macOS (gcc or clang):

```sh
gcc -O2 -o t test_power_log.c ../../firmware/main/ds1307.c ../../firmware/main/power_log.c && ./t
gcc -O2 -c -o ds1307_pure.o ../../firmware/main/ds1307.c
gcc -O2 -DESP_PLATFORM -Istub -o sim sim_power_log.c ds1307_pure.o -Wl,--wrap=time,--wrap=settimeofday && ./sim
```

Windows (`pip install ziglang`; the files replace `--wrap`, `setenv` and `gmtime_r` by themselves):

```sh
python -m ziglang cc -O2 -o t.exe test_power_log.c ../../firmware/main/ds1307.c ../../firmware/main/power_log.c
t.exe
python -m ziglang cc -O2 -c -o ds1307_pure.o ../../firmware/main/ds1307.c
python -m ziglang cc -O2 -DESP_PLATFORM -Istub -o sim.exe sim_power_log.c ds1307_pure.o
sim.exe
```

Expected / risultato atteso: `Tutti i test superati` and `Simulazione: tutto come previsto`.
