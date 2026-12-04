#!/usr/bin/env bash
#
# Неинтерактивный прогон всех сценариев лабораторной работы pr1.
# Запуск из WSL (Ubuntu): bash pr1/src/tests/run_all.sh
#
# Сборка: pr1/src/build, логи прогона: $RUN_DIR (по умолчанию /tmp/pr1-test-run)
#
set -u

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
SRC_DIR=$(cd -- "$SCRIPT_DIR/.." && pwd)
BUILD_DIR="$SRC_DIR/build"
# Сценарии выполняются в tmpfs: на DrvFs (/mnt/c) нельзя создать сокет AF_UNIX
# ("bind: Operation not supported"), а файлы-сокеты создаются в текущем каталоге.
RUN_DIR="${PR1_RUN_DIR:-/tmp/pr1-test-run}"

PASSED=0
FAILED=0
PIDS=()

log()  { printf '\n=== %s ===\n' "$1"; }
ok()   { PASSED=$((PASSED + 1)); printf 'PASS  %s\n' "$1"; }
bad()  { FAILED=$((FAILED + 1)); printf 'FAIL  %s\n' "$1"; }

cleanup() {
	local p
	for p in ${PIDS[@]:-}; do
		[[ -n "$p" ]] || continue
		pkill -TERM -P "$p" >/dev/null 2>&1
		kill -TERM "$p" >/dev/null 2>&1
	done
	wait 2>/dev/null
}
trap cleanup EXIT

check_contains() { # label, pattern, file
	if grep -qF -- "$2" "$3"; then
		ok "$1"
	else
		bad "$1"
		printf '      ожидалось в %s: %s\n' "$3" "$2"
		sed 's/^/      | /' "$3" 2>/dev/null
	fi
}

wait_for_socket() { # path [tries]
	local path=$1 tries=${2:-150} i
	for ((i = 0; i < tries; i++)); do
		[[ -S "$path" ]] && return 0
		sleep 0.1
	done
	return 1
}

wait_for_listen() { # port [tries]
	local port=$1 tries=${2:-150} i
	for ((i = 0; i < tries; i++)); do
		if ss -ltn 2>/dev/null | grep -q ":$port[[:space:]]"; then
			return 0
		fi
		sleep 0.1
	done
	return 1
}

start_server() { # dir, name, binary
	local dir=$1 name=$2 bin=$3 pid
	( cd "$dir" && exec "$bin" ) > "$dir/$name.log" 2>&1 &
	pid=$!
	PIDS+=("$pid")
	printf '%d' "$pid"
}

stop_pid() { # pid
	pkill -TERM -P "$1" >/dev/null 2>&1
	kill -TERM "$1" >/dev/null 2>&1
	wait "$1" 2>/dev/null
}

wait_exit() { # pid [tries of 0.2 s]
	local pid=$1 tries=${2:-150} i
	for ((i = 0; i < tries; i++)); do
		kill -0 "$pid" 2>/dev/null || return 0
		sleep 0.2
	done
	return 1
}

## 0. Сборка ---------------------------------------------------------------
log 'Сборка проекта'
mkdir -p "$BUILD_DIR"

if ! cmake -S "$SRC_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release \
	>"$BUILD_DIR/configure.log" 2>&1; then
	printf 'FAIL  конфигурация CMake\n'
	tail -n 30 "$BUILD_DIR/configure.log"
	exit 1
fi
ok 'конфигурация CMake'

if ! cmake --build "$BUILD_DIR" -j "$(nproc)" >"$BUILD_DIR/build.log" 2>&1; then
	printf 'FAIL  сборка\n'
	tail -n 40 "$BUILD_DIR/build.log"
	exit 1
fi
ok 'сборка (лог: build/build.log)'

if grep -q 'warning:' "$BUILD_DIR/build.log"; then
	printf '      предупреждения компилятора:\n'
	grep -F 'warning:' "$BUILD_DIR/build.log" | sed 's/^/      | /'
fi

# Каталог по умолчанию очищается; заданный через PR1_RUN_DIR — нет.
if [[ -z "${PR1_RUN_DIR:-}" ]]; then
	rm -rf "$RUN_DIR"
fi
mkdir -p "$RUN_DIR"
log '1. socketpair — обмен между родителем и потомком'
d="$RUN_DIR/socketpair"
mkdir -p "$d"
timeout 40 "$BUILD_DIR/socketpair" > "$d/out.log" 2>&1
rc=$?
if [[ $rc -eq 0 ]]; then ok 'программа завершилась с кодом 0'
else bad "программа завершилась с кодом $rc (см. $d/out.log)"; fi

check_contains 'родитель напечатал p->c:0' 'p->c:0' "$d/out.log"
check_contains 'потомок напечатал c->p: 1' 'c->p: 1' "$d/out.log"
check_contains 'последнее сообщение родителя p->c:8' 'p->c:8' "$d/out.log"
p_lines=$(grep -c '^p->' "$d/out.log")
c_lines=$(grep -c '^c->' "$d/out.log")
if [[ $p_lines -eq 5 && $c_lines -eq 5 ]]; then
	ok 'по 5 сообщений в каждую сторону'
else
	bad "сообщений: p-> $p_lines, c-> $c_lines (ожидалось 5 и 5)"
fi

## 2. echo_server / echo_client (шаг 3, AF_UNIX) --------------------------
log '2. echo_server / echo_client — шаг 3, сокет UNIX'
d="$RUN_DIR/echo"
mkdir -p "$d"
srv=$(start_server "$d" server "$BUILD_DIR/echo_server")
if wait_for_socket "$d/echo_socket"; then
	ok 'сервер создал файл-сокет echo_socket в текущем каталоге'
else
	bad 'файл-сокет echo_socket не появился'
fi

printf 'hello\nworld\n' > "$d/client.in"
( cd "$d" && exec timeout 20 "$BUILD_DIR/echo_client" \
	< "$d/client.in" > "$d/client.log" 2>&1 )
rc=$?
if [[ $rc -eq 0 ]]; then ok 'клиент завершился с кодом 0'
else bad "клиент завершился с кодом $rc"; fi

check_contains 'клиент получил эхо первой строки' 'echo> hello' "$d/client.log"
check_contains 'клиент получил эхо второй строки' 'echo> world' "$d/client.log"
check_contains 'сервер зарегистрировал подключение' 'Connected.' "$d/server.log"
stop_pid "$srv"

## 3. sock_c_i_srv / sock_c_i_clt (шаг 4, AF_INET) -----------------------
log '3. sock_c_i_srv / sock_c_i_clt — шаг 4, сокет Internet'
d="$RUN_DIR/inet"
mkdir -p "$d"
srv=$(start_server "$d" server "$BUILD_DIR/sock_c_i_srv")
if wait_for_listen 6996; then
	ok 'сервер слушает порт 6996 (htons(PORT))'
else
	bad 'сервер не занял порт 6996'
fi

printf 'hello\n.\n' > "$d/client.in"
timeout 20 "$BUILD_DIR/sock_c_i_clt" localhost \
	< "$d/client.in" > "$d/client.log" 2>&1
rc=$?
if [[ $rc -eq 0 ]]; then ok 'клиент с аргументом localhost завершился с кодом 0'
else bad "клиент завершился с кодом $rc"; fi

check_contains 'сервер вернул строку в верхнем регистре' 'HELLO' "$d/client.log"
if grep -qF 'hello' "$d/client.log"; then
	bad 'строчная строка пришла без перевода в верхний регистр'
else
	ok 'строки пришли только в верхнем регистре'
fi
stop_pid "$srv"

## 4. sock_c_u_srv / sock_c_u_clt (AF_UNIX, 10 сообщений) ----------------
log '4. sock_c_u_srv / sock_c_u_clt — сокет UNIX, 10 сообщений'
d="$RUN_DIR/unix"
mkdir -p "$d"
srv=$(start_server "$d" server "$BUILD_DIR/sock_c_u_srv")
if wait_for_socket "$d/my_sock"; then
	ok 'сервер создал файл-сокет my_sock'
else
	bad 'файл-сокет my_sock не появился'
fi

( cd "$d" && exec timeout 20 "$BUILD_DIR/sock_c_u_clt" \
	> "$d/client.log" 2>&1 )
rc=$?
if [[ $rc -eq 0 ]]; then ok 'клиент завершился с кодом 0'
else bad "клиент завершился с кодом $rc"; fi

if wait_exit "$srv" 150; then
	ok 'сервер прочитал все сообщения и завершился'
else
	bad 'сервер не завершился за 30 с'
fi

check_contains 'сервер получил первое сообщение' 's-> c: 1' "$d/server.log"
check_contains 'сервер получил десятое сообщение' 's-> c: 10' "$d/server.log"
rx=$(grep -c 's-> c:' "$d/server.log")
if [[ $rx -eq 10 ]]; then ok 'получено ровно 10 сообщений'
else bad "получено сообщений: $rx (ожидалось 10)"; fi
if [[ -S "$d/my_sock" ]]; then bad 'файл-сокет my_sock остался после clean_up'
else ok 'clean_up удалил файл-сокет my_sock'; fi
stop_pid "$srv"

## 5. echo_server с выводом на сервере, два клиента (шаг 5) --------------
log '5. echo_server — шаг 5, вывод на сервере и два клиента'
d="$RUN_DIR/echo-two-clients"
mkdir -p "$d"
srv=$(start_server "$d" server "$BUILD_DIR/echo_server")
if wait_for_socket "$d/echo_socket"; then
	ok 'сервер слушает echo_socket'
else
	bad 'файл-сокет echo_socket не появился'
fi

printf 'one\n' > "$d/c1.in"
printf 'two\n' > "$d/c2.in"
( cd "$d" && exec timeout 20 "$BUILD_DIR/echo_client" \
	< "$d/c1.in" > "$d/c1.log" 2>&1 ) &
c1=$!
( cd "$d" && exec timeout 20 "$BUILD_DIR/echo_client" \
	< "$d/c2.in" > "$d/c2.log" 2>&1 ) &
c2=$!
wait "$c1"; rc1=$?
wait "$c2"; rc2=$?

if [[ $rc1 -eq 0 && $rc2 -eq 0 ]]; then ok 'оба клиента завершились с кодом 0'
else bad "коды клиентов: $rc1, $rc2"; fi

check_contains 'первый клиент получил эхо своей строки' 'echo> one' "$d/c1.log"
check_contains 'второй клиент получил эхо своей строки' 'echo> two' "$d/c2.log"
check_contains 'сервер вывел запрос первого клиента' \
	'received from client: one' "$d/server.log"
check_contains 'сервер вывел запрос второго клиента' \
	'received from client: two' "$d/server.log"
conn=$(grep -c 'Connected.' "$d/server.log")
if [[ $conn -eq 2 ]]; then ok 'сервер зарегистрировал оба подключения'
else bad "подключений в логе сервера: $conn (ожидалось 2)"; fi
stop_pid "$srv"

## Итог -------------------------------------------------------------------
log 'Итог'
printf 'PASS: %d   FAIL: %d\n' "$PASSED" "$FAILED"
printf 'Логи прогона: %s\n' "$RUN_DIR"

[[ $FAILED -eq 0 ]]