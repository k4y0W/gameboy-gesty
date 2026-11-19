# Działająca wersja: detektor położenia dłoni (model v2), 2026-11-08

Stan sprzed dodania menu, przycisków i buzzera. Sterowanie dłonią potwierdzone na płytce.

- `n6/build/n6.elf`: gotowy firmware (obrót obrazu 180°, bez lustra).
  Wgranie bez budowania: z katalogu `n6/` projektu uruchom
  `./run.sh`, ale najpierw podmień `build/n6.elf` na ten plik,
  albo skopiuj `n6/src` i `core/` stąd z powrotem i zbuduj (`make`).
- `tools/model_grid_v2/grid_int8.tflite`: model; wagi w C są w `core/include/gesture_net_data.h`.
