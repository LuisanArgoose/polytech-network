#!/usr/bin/env bash
# Пробник возможностей ядра: nft ct count, iptables connlimit/hashlimit/recent.
set -u

nft delete table ip pobe 2>/dev/null

echo "=== nft: ct count ==="
nft add table ip probe
nft add chain ip probe input '{ type filter hook input priority 0; policy accept; }'
echo "chain_rc=$?"
nft add rule ip probe input tcp dport 22 ct state new meter m_probe { ip saddr ct count over 3 } counter reject with icmp type port-unreachable
echo "rule_rc=$?"
nft list table ip probe
nft delete table ip probe
echo

echo "=== iptables: connlimit ==="
modprobe xt_connlimit 2>&1; echo "modprobe_rc=$?"
iptables -A INPUT -p tcp --syn --dport 19999 -m connlimit --connlimit-above 3 --connlimit-mask 32 -j REJECT
echo "connlimit_rc=$?"
iptables -L INPUT -n -v | grep 19999
iptables -D INPUT -p tcp --syn --dport 19999 -m connlimit --connlimit-above 3 --connlimit-mask 32 -j REJECT
echo

echo "=== iptables: hashlimit ==="
iptables -A INPUT -p tcp --dport 19999 -m hashlimit --hashlimit-above 5/sec --hashlimit-burst 5 --hashlimit-mode srcip --hashlimit-name probe -j DROP
echo "hashlimit_rc=$?"
iptables -L INPUT -n -v | grep 19999
iptables -D INPUT -p tcp --dport 19999 -m hashlimit --hashlimit-above 5/sec --hashlimit-burst 5 --hashlimit-mode srcip --hashlimit-name probe -j DROP
echo

echo "=== iptables: recent ==="
iptables -A INPUT -p tcp --dport 19999 -m recent --name probe --set -j ACCEPT
echo "recent_rc=$?"
iptables -L INPUT -n -v | grep 19999
iptables -D INPUT -p tcp --dport 19999 -m recent --name probe --set -j ACCEPT
echo

echo "=== conntrack / ss ==="
conntrack -F; echo "conntrack_F_rc=$?"
ss -s