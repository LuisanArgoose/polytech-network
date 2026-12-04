#!/usr/bin/env python3
"""Опыт: исчерпание дескрипторов клиентом.

Скрипт ставит себе мягкий лимит дескрипторов, открывает соединения с
сервером одно за другим и печатает, на каком по счёту соединении ядро
отказывает и с какой ошибкой. Отдельный клиент для этого не нужен.

  python3 fd_limit.py 32 127.0.0.1 1068
"""
import resource
import socket
import sys

limit = int(sys.argv[1]) if len(sys.argv) > 1 else 32
host = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"
port = int(sys.argv[3]) if len(sys.argv) > 3 else 1068

resource.setrlimit(resource.RLIMIT_NOFILE, (limit, limit))
print("мягкий лимит дескрипторов:", resource.getrlimit(resource.RLIMIT_NOFILE)[0])

socks = []
try:
    while True:
        socks.append(socket.create_connection((host, port)))
except OSError as exc:
    print("установлено соединений:", len(socks))
    print("попытка номер %d отклонена: %s" % (len(socks) + 1, exc))