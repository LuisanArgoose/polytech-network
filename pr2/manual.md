# Пошаговый запуск pr2 в WSL

Этот мануал повторяет рабочий сценарий запуска из WSL. Порт сервера — `1066`.

## 1. Перейти в проект

Откройте Ubuntu/WSL. Выполняйте команды по очереди:

```bash
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
```

Проверка каталога:

```bash
pwd
```

Ожидается:

```text
/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
```

`B` — переменная Bash с путём к папке `build`. Поэтому:

```bash
$B/server_game
```

означает запуск:

```text
/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build/server_game
```

Не вводите `$` перед обычными командами. `$` нужен при обращении к переменной, например `$B`.

## 2. Установить netstat

Если `netstat` ещё не установлен:

```bash
sudo apt install net-tools
```

Пароль WSL при вводе не отображается — это нормально.

Проверка:

```bash
command -v netstat
```

Должно быть примерно:

```text
/usr/bin/netstat
```

## 3. Собрать проект

Если папки `build` или программ ещё нет:

```bash
cmake -S . -B build
cmake --build build -j"$(nproc)"
```

Проверить программы:

```bash
ls -l "$B/server_game" "$B/server_game_multi"
```

## 4. Запустить сервер

Оставьте первый терминал открытым. Это **Терминал 1**:

```bash
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
$B/server_game
```

Нормальный вывод:

```text
start to listen
```

После этой строки программа не возвращает приглашение оболочки: сервер продолжает работать и ждёт клиента. Это правильно. Не запускайте `$B/server_game` повторно, пока предыдущий сервер работает.

## 5. Проверить LISTEN во втором терминале

Откройте **Терминал 2** и выполните:

```bash
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
netstat -antp | grep :1066
```

Ожидаемая строка похожа на:

```text
tcp  0  0 0.0.0.0:1066  0.0.0.0:*  LISTEN  12345/./build/server_game
```

`12345` — только пример. У тебя будет другое число — это PID сервера.

`LISTEN` означает, что порт слушается. Используй `grep :1066`, а не `grep 1066`: двоеточие отбирает именно порт и не цепляет посторонние числа вроде `106625`.

Команда из задания без PID:

```bash
netstat -a | grep 1066
```

Но для точной проверки сервера лучше использовать:

```bash
netstat -antp | grep :1066
```

## 6. Найти PID и остановить сервер

PID можно получить так:

```bash
pgrep -x server_game
```

Или взять из последней колонки вывода `netstat`.

Остановить по PID:

```bash
kill 12345
```

Вместо `12345` подставь настоящее число.

Остановить по имени:

```bash
pkill -x server_game
```

После остановки в Терминале 1 появится:

```text
Terminated
```

Это означает, что процесс завершён сигналом. Это не ошибка программы.

## 7. Запустить игру через telnet

Сначала сервер должен работать в Терминале 1:

```bash
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
$B/server_game
```

В Терминале 2:

```bash
telnet localhost 1066
```

Вводи буквы по одной:

```text
g
r
e
n
```

Ожидаемый результат:

```text
You won! The word is green
Connection closed by foreign host.
```

Строка в Терминале 1:

```text
guess_word start
```

означает, что сервер принял клиента и начал игру. Это нормальный вывод. Если строка появилась несколько раз, значит было несколько подключений клиентов.

Пока telnet подключён, проверка соединения:

```bash
netstat -antp | grep :1066 | grep ESTABLISHED
```

Для выхода из telnet нажми `Ctrl+]`, затем введи:

```text
quit
```

## 8. Два клиента на итеративном сервере

Очистить старый запуск:

```bash
pkill telnet
pkill -x server_game
```

В Терминале 1:

```bash
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
$B/server_game
```

В Терминале 2 запусти первого клиента:

```bash
telnet localhost 1066
```

Не заканчивая первую игру, в Терминале 3 запусти второго:

```bash
telnet localhost 1066
```

Второй клиент может подключиться, но не получить игровое приветствие. Это ожидаемо: итеративный сервер занят первым клиентом и обслуживает клиентов по одному.

Проверка:

```bash
netstat -antp | grep :1066
```

После опыта:

```bash
pkill telnet
pkill -x server_game
```

## 9. Конкурентный сервер

В Терминале 1:

```bash
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
$B/server_game_multi
```

В Терминале 2 и Терминале 3 одновременно:

```bash
telnet localhost 1066
```

Оба клиента должны получить приветствие.

PID родительского процесса:

```bash
pgrep -x server_game_multi
```

Проверка дочерних процессов (замени `20000` на свой PID):

```bash
ps -o pid,ppid,stat,cmd --ppid 20000
```

Проверка зомби:

```bash
ps -eo pid,ppid,stat,cmd | awk '$3 ~ /^Z/'
```

Пустой вывод означает, что зомби нет.

После опыта:

```bash
pkill telnet
pkill -x server_game_multi
```

## 10. Автоматический запуск

Из каталога `src`:

```bash
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
bash tests/demo.sh all
```

Отдельные режимы:

```bash
bash tests/demo.sh iterative
bash tests/demo.sh multi
bash tests/zombie_check.sh
```

## 11. Если снова появился `Address already in use`

Полностью очисти старые процессы:

```bash
pkill telnet
pkill -x server_game
pkill -x server_game_multi
```

Проверь порт:

```bash
netstat -antp | grep :1066
```

Если есть `LISTEN`, возьми PID из последней колонки и выполни:

```bash
kill PID
```

Например:

```bash
kill 12345
```

Строки `TIME_WAIT` после остановки допустимы: это закрытые TCP-соединения, а не работающий сервер.

Твой основной рабочий запуск выглядит так:

```bash
B=/mnt/c/Users/Роман/source/repos/polytech/network/pr2/src/build
cd /mnt/c/Users/Роман/source/repos/polytech/network/pr2/src
$B/server_game
```
