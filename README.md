# fsfs

Универсальная файловая система на `C` и `libfuse3` с октрытым `api` с несколькими реализациями: PostgreSQL, GitHub.

## Зависимости

- `gcc` или `clang`
- `cmake`
- `pkg-config`
- `libfuse3`

## Сборка

Команда ниже для сборки.

```sh 
cmake -B build
cmake --build build
```

## Запуск

Для запуска. 

```bash
mkdir -p mnt
./build/fsfs -f mnt
```

Для размонтирования.

```bash
fusermount3 -u mnt
```
