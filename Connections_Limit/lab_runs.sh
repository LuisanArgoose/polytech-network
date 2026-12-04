#!/usr/bin/env bash
# Сценарий прогона лабораторной работы "Ограничение количества соединений".
# Запуск от root из каталога работы:  bash lab_runs.sh
# Логи прогона копятся в /tmp/lab_runs_out и в конце копируются в runs/:
#   01_env.txt        окружение и исходное состояние фильтров
#   02_iptables.txt   попытка варианта из задания на xt_connlimit
#   03_nft_ssh.txt    лимит ssh через nft ct count
#   04_nft_port.txt   лимит своего сервера на порту 1066
#   05_limits.txt     лимит дескрипторов и лимит уровня приложения
#   06_ddos.txt       параметры стека и счётчики защиты от DDoS
#   07_cleanup.txt    снятие правил, итоговое состояние
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
RUNS=/tmp/lab_runs_out
mkdir -p "$RUNS"

SSH_KEY=/tmp/lab_connlimit_key
SSH_MARK=lab-connlimit
PORT=1066
APP_PORT=1067
FD_PORT=1068

SSH_OPTS=(-i "$SSH_KEY" -o BatchMode=yes -o StrictHostKeyChecking=no
          -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=3)

SSH_PIDS=()
HOLD_PIDS=()
SRV_PIDS=()

x() { printf '\n$ %s\n' "$*"; "$@"; }
q() { printf '\n$ %s\n' "$1"; bash -c "$1"; }
end() { printf '\n# --- конец секции %s ---\n' "$1"; }

setup_ssh() {
    mkdir -p /root/.ssh
    chmod 700 /root/.ssh
    rm -f "$SSH_KEY" "$SSH_KEY.pub"
    ssh-keygen -q -t ed25519 -N '' -C "$SSH_MARK" -f "$SSH_KEY"
    sed -i "/$SSH_MARK/d" /root/.ssh/authorized_keys 2>/dev/null
    cat "$SSH_KEY.pub" >> /root/.ssh/authorized_keys
    chmod 600 /root/.ssh/authorized_keys
}

teardown_ssh() {
    sed -i "/$SSH_MARK/d" /root/.ssh/authorized_keys 2>/dev/null
    rm -f "$SSH_KEY" "$SSH_KEY.pub"
}

kill_all() {
    if [ ${#SSH_PIDS[@]} -gt 0 ]; then kill "${SSH_PIDS[@]}" 2>/dev/null; fi
    if [ ${#HOLD_PIDS[@]} -gt 0 ]; then kill "${HOLD_PIDS[@]}" 2>/dev/null; fi
    if [ ${#SRV_PIDS[@]} -gt 0 ]; then kill "${SRV_PIDS[@]}" 2>/dev/null; fi
    pkill -f 'sock_server.py' 2>/dev/null
    pkill -f 'nc 127.0.0.1' 2>/dev/null
    SSH_PIDS=(); HOLD_PIDS=(); SRV_PIDS=()
}

trap 'kill_all; teardown_ssh' EXIT

# ---------------------------------------------------------------- 01. окружение
{
    printf '$ %s\n' "date '+%Y-%m-%d %H:%M %Z'"
    date '+%Y-%m-%d %H:%M %Z'
    x uname -sr
    q 'grep PRETTY_NAME /etc/os-release'
    x nft --version
    x iptables --version
    q 'conntrack --version | head -n 1'
    q 'nc -h 2>&1 | head -n 1'
    x ssh -V
    echo
    echo '--- sshd ---'
    x systemctl is-active ssh
    q "ss -tlnp | grep ':22'"
    q "sshd -T | grep -E '^(port|passwordauthentication|pubkeyauthentication|permitrootlogin)'"
    echo
    echo '--- лимиты и параметры стека ---'
    q 'echo "soft nofile = $(ulimit -Sn), hard nofile = $(ulimit -Hn)"'
    q 'echo "fs.file-max = $(cat /proc/sys/fs/file-max)"'
    q 'sysctl net.ipv4.tcp_syncookies net.ipv4.tcp_max_syn_backlog net.core.somaxconn'
    q 'echo "nf_conntrack_max   = $(cat /proc/sys/net/netfilter/nf_conntrack_max)"'
    q 'echo "nf_conntrack_count = $(cat /proc/sys/net/netfilter/nf_conntrack_count)"'
    q 'command -v nginx || echo "не установлено"'
    q 'command -v fail2ban-client || echo "не установлено"'
    q 'command -v ddos-deflate || echo "не установлено"'
    echo
    echo '--- исходное состояние фильтров ---'
    x nft list ruleset
    x iptables -L INPUT -n -v
    end 01
} >"$RUNS/01_env.txt" 2>&1

# ------------------------------------------ 02. вариант из задания: xt_connlimit
{
    echo 'Правило из текста задания:'
    printf '  iptables -A INPUT -p tcp --syn --dport 22 -m connlimit --connlimit-above 3 -j REJECT\n'
    echo
    bash connlimit.sh iptables
    echo "[exit=$?]"
    echo
    echo '--- каталог модулей ядра ---'
    q 'ls -A "/lib/modules/$(uname -r)" | head -n 5; echo "файлов: $(ls -A /lib/modules/$(uname -r) | wc -l)"'
    echo
    echo '--- соседние модули того же семейства ---'
    x modprobe xt_hashlimit
    x modprobe xt_recent
    end 02
} >"$RUNS/02_iptables.txt" 2>&1

# ------------------------------------------------ 03. nftables: лимит на ssh (3)
setup_ssh
{
    x bash connlimit.sh install
    x nft list table ip limit_lab
    echo
    echo '# три ssh-сессии в фоне, каждая держит соединение живым'
    printf '$ ssh -i %s -o BatchMode=yes root@127.0.0.1 "sleep 300"   (трижды в фоне)\n' "$SSH_KEY"
    for i in 1 2 3; do
        ssh "${SSH_OPTS[@]}" root@127.0.0.1 'sleep 300' &
        SSH_PIDS+=($!)
    done
    sleep 5
    echo
    echo '--- установленные соединения на порт 22 ---'
    q "ss -tn state established '( sport = :22 )'"
    q "ss -tn state established '( sport = :22 )' | tail -n +2 | wc -l"
    echo
    echo '--- записи таблицы соединений для порта 22 ---'
    q 'conntrack -L -p tcp --dport 22 2>/dev/null | wc -l'
    echo
    echo '--- четвёртая попытка ---'
    printf '$ ssh -i %s root@127.0.0.1 "echo ok"\n' "$SSH_KEY"
    ssh "${SSH_OPTS[@]}" root@127.0.0.1 'echo ok'
    echo "[exit=$?]"
    echo
    echo '--- счётчики правил после отказа ---'
    x nft list table ip limit_lab
    echo
    echo '--- уже установленные сессии не оборваны ---'
    q "ss -tn state established '( sport = :22 )' | tail -n +2 | wc -l"
    kill_all
    sleep 2
    echo
    echo '--- после закрытия сессий ---'
    q "ss -tn state established '( sport = :22 )' | tail -n +2 | wc -l"
    end 03
} >"$RUNS/03_nft_ssh.txt" 2>&1
# --------------------------------------- 04. nftables: лимит на свой порт 1066
{
    echo '# пересоздание таблицы сбрасывает счётчики метра ct count'
    x bash connlimit.sh reset
    x bash connlimit.sh install
    x nft list table ip limit_lab
    echo
    echo '# свой сервер на порту 1066: backlog 16, лимита на уровне приложения нет'
    printf '$ python3 sock_server.py --port 1066 --backlog 16 &\n'
    python3 "$HERE/sock_server.py" --port "$PORT" --backlog 16 >"$RUNS/port1066.log" 2>&1 &
    SRV_PIDS+=($!)
    sleep 1
    q "ss -tlnp | grep ':$PORT'"
    echo
    printf '$ sleep 30 | nc 127.0.0.1 1066 &   (два клиента в фоне)\n'
    for i in 1 2; do ( sleep 30 | nc 127.0.0.1 "$PORT" ) & HOLD_PIDS+=($!); done
    sleep 2
    echo
    echo '--- установленные соединения на порт 1066 ---'
    q "ss -tn state established '( sport = :1066 )'"
    echo
    echo '--- третий клиент ---'
    printf '$ nc -v -w 3 127.0.0.1 1066 < /dev/null\n'
    nc -v -w 3 127.0.0.1 "$PORT" </dev/null
    echo "[exit=$?]"
    echo
    echo '--- счётчик отклонённых ---'
    x nft list table ip limit_lab
    echo
    echo '--- журнал сервера ---'
    cat "$RUNS/port1066.log"
    kill_all
    sleep 1
    end 04
} >"$RUNS/04_nft_port.txt" 2>&1

# --------------------------- 05. лимит дескрипторов и лимит уровня приложения
{
    echo '# правила сняты, чтобы лимит nft не мешал опыту с дескрипторами'
    x bash connlimit.sh reset
    echo
    echo '--- лимиты дескрипторов ---'
    q 'echo "soft nofile = $(ulimit -Sn), hard nofile = $(ulimit -Hn)"'
    q 'echo "fs.file-max = $(cat /proc/sys/fs/file-max)"'
    q 'grep -v "^#" /etc/security/limits.conf | grep -v "^$" || echo "настроек нет"'
    MAINPID=$(systemctl show -p MainPID --value ssh)
    q "grep 'open files' /proc/$MAINPID/limits"
    q "echo \"открытых дескрипторов у sshd: \$(ls /proc/$MAINPID/fd | wc -l)\""
    echo
    echo '--- исчерпание дескрипторов клиентом при soft nofile = 32 ---'
    printf '$ python3 sock_server.py --port 1068 --backlog 64 &\n'
    python3 "$HERE/sock_server.py" --port "$FD_PORT" --backlog 64 >"$RUNS/port1068.log" 2>&1 &
    SRV_PIDS+=($!)
    sleep 1
    q "python3 fd_limit.py 32 127.0.0.1 1068"
    echo "[exit=$?]"
    kill_all
    echo
    echo '--- лимит на уровне приложения ---'
    printf '$ python3 sock_server.py --port 1067 --limit 2 &\n'
    python3 "$HERE/sock_server.py" --port "$APP_PORT" --limit 2 >"$RUNS/app1067.log" 2>&1 &
    SRV_PIDS+=($!)
    sleep 1
    printf '$ python3 -c "<клиент читает приветствие и держит соединение>" &   (дважды)\n'
    for i in 1 2; do
        python3 -c "import socket, time
s = socket.create_connection(('127.0.0.1', $APP_PORT))
print('клиент: ' + s.recv(16).decode().strip())
time.sleep(25)" &
        HOLD_PIDS+=($!)
    done
    sleep 4
    echo
    printf '$ python3 -c "<третий клиент>"\n'
    python3 -c "import socket
s = socket.create_connection(('127.0.0.1', $APP_PORT))
print('клиент: ' + s.recv(16).decode().strip())
s.close()"
    echo
    echo '--- журнал сервера ---'
    cat "$RUNS/app1067.log"
    kill_all
    end 05
} >"$RUNS/05_limits.txt" 2>&1

# ---------------------------------------- 06. параметры стека и защита от DDoS
{
    echo '# правила сняты: параметры стека и счётчики ядра'
    x bash connlimit.sh reset
    echo
    echo '--- параметры, влияющие на устойчивость к SYN-флуду ---'
    x sysctl net.ipv4.tcp_syncookies net.ipv4.tcp_max_syn_backlog net.core.somaxconn
    BACKLOG=$(sysctl -n net.ipv4.tcp_max_syn_backlog)
    x sysctl -w net.ipv4.tcp_max_syn_backlog=4096
    q 'sysctl -n net.ipv4.tcp_max_syn_backlog'
    x sysctl -w "net.ipv4.tcp_max_syn_backlog=$BACKLOG"
    echo
    echo '--- счётчики обработки SYN и переполнения очереди ---'
    q "nstat -az | grep -Ei 'syncookies|listenoverflow|listendrop|reqqfulldrop'"
    echo
    echo '--- сводка по сокетам ---'
    x ss -s
    echo
    echo '--- таблица соединений ---'
    x conntrack -C
    q 'echo "nf_conntrack_count = $(cat /proc/sys/net/netfilter/nf_conntrack_count)"'
    q 'echo "nf_conntrack_max   = $(cat /proc/sys/net/netfilter/nf_conntrack_max)"'
    echo
    echo '--- средства прикладного уровня в системе ---'
    q 'for p in nginx fail2ban-client ddos-deflate; do printf "%-16s %s\n" "$p" "$(command -v "$p" || echo "не установлено")"; done'
    end 06
} >"$RUNS/06_ddos.txt" 2>&1

# ------------------------------------------------------------- 07. итог и сброс
teardown_ssh
{
    echo '# снятие всех правил работы'
    x bash connlimit.sh reset
    echo
    x nft list ruleset
    x iptables -L INPUT -n -v
    x conntrack -C
    echo
    echo '--- временный ключ удалён из authorized_keys ---'
    q "(grep -c '$SSH_MARK' /root/.ssh/authorized_keys || true)"
    echo
    echo '--- порты 1066-1068 освобождены ---'
    q "ss -tlnp | grep -E ':(1066|1067|1068)\b' || echo 'никто не слушает'"
    end 07
} >"$RUNS/07_cleanup.txt" 2>&1

rm -rf "$HERE/runs"
cp -r "$RUNS" "$HERE/runs"
echo "Готово. Логи скопированы в $HERE/runs"
ls -l "$HERE/runs"