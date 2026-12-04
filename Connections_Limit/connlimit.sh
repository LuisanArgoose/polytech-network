#!/usr/bin/env bash
# Лабораторная работа "Ограничение количества соединений".
# Ограничение числа одновременных соединений с одного IP-адреса клиента.
#
# Использование (от root):
#   bash connlimit.sh install [SSH_ЛИМИТ] [ПОРТ] [ЛИМИТ_ПОРТА]
#   bash connlimit.sh show
#   bash connlimit.sh reset
#   bash connlimit.sh iptables [SSH_ЛИМИТ]
#
# install  - создать таблицу nftables и правила для ssh и своего порта
# show     - показать правила, счётчики и текущие соединения
# reset    - снять правила и очистить таблицу соединений
# iptables - вариант из задания на модуле xt_connlimit (нужен обычный kernel)

set -u

TABLE=limit_lab
SSH_PORT=22
SSH_LIMIT=${2:-3}
PORT=${3:-1066}
PORT_LIMIT=${4:-2}

if [ "$(id -u)" -ne 0 ]; then
    echo "Запускать от root: sudo bash $0 $*" >&2
    exit 1
fi

drop_table() {
    nft delete table ip "$TABLE" 2>/dev/null || true
}

drop_iptables() {
    iptables -D INPUT -p tcp --syn --dport "$SSH_PORT" \
        -m connlimit --connlimit-above "$SSH_LIMIT" --connlimit-mask 32 -j REJECT 2>/dev/null || true
    iptables -D INPUT -p tcp --syn --dport "$PORT" \
        -m connlimit --connlimit-above "$PORT_LIMIT" --connlimit-mask 32 -j REJECT 2>/dev/null || true
}

case "${1:-install}" in
install)
    drop_table
    drop_iptables
    conntrack -F

    nft add table ip "$TABLE"
    nft add chain ip "$TABLE" input '{ type filter hook input priority 0; policy accept; }'

    # Не более SSH_LIMIT одновременных соединений с одного адреса.
    nft add rule ip "$TABLE" input tcp dport "$SSH_PORT" ct state new \
        meter ssh_per_ip "{ ip saddr ct count over $SSH_LIMIT }" \
        counter reject with icmp type port-unreachable

    # То же для своего сервера на порту PORT.
    nft add rule ip "$TABLE" input tcp dport "$PORT" ct state new \
        meter port_per_ip "{ ip saddr ct count over $PORT_LIMIT }" \
        counter reject with icmp type port-unreachable

    echo "=== Правила nftables ==="
    nft list table ip "$TABLE"
    ;;
show)
    echo "=== Правила nftables ==="
    nft list table ip "$TABLE" 2>/dev/null || echo "таблицы $TABLE нет"
    echo
    echo "=== Установленные соединения на ssh ($SSH_PORT) и порт $PORT ==="
    ss -tn state established "( sport = :$SSH_PORT or sport = :$PORT )"
    echo
    echo "=== Записей в таблице соединений ==="
    conntrack -C 2>/dev/null || echo "conntrack недоступен"
    ;;
reset)
    drop_table
    drop_iptables
    conntrack -F
    echo "=== После сброса ==="
    nft list table ip "$TABLE" 2>/dev/null || echo "таблицы $TABLE нет"
    iptables -L INPUT -n -v | grep -E "connlimit|$SSH_PORT|$PORT" || echo "правил connlimit нет"
    ;;
iptables)
    echo "=== Вариант из задания: iptables + xt_connlimit ==="
    modprobe xt_connlimit 2>&1 || true
    if iptables -A INPUT -p tcp --syn --dport "$SSH_PORT" \
            -m connlimit --connlimit-above "$SSH_LIMIT" --connlimit-mask 32 -j REJECT; then
        echo "правило установлено:"
        iptables -L INPUT -n -v --line-numbers | grep connlimit
    else
        echo "правило не установлено: модуль xt_connlimit отсутствует в ядре" >&2
        echo "каталог модулей: /lib/modules/$(uname -r)" >&2
        ls -A "/lib/modules/$(uname -r)" 2>&1 | head -5 >&2
        echo "рабочая замена: nft ct count (режим install)" >&2
        exit 1
    fi
    ;;
*)
    echo "Неизвестный режим: $1" >&2
    echo "Допустимо: install | show | reset | iptables" >&2
    exit 2
    ;;
esac