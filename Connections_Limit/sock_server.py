#!/usr/bin/env python3
"""Сокет-сервер с необязательным лимитом одновременных соединений.

Без --limit сервер принимает всех подряд и держит соединение до закрытия
клиентом; с --limit N он отвечает REJECT и закрывает сокет всем, кто пришёл
сверх N одновременных. Это ограничение уровня приложения: ядро и межсетевой
экран о нём ничего не знают.

  python3 sock_server.py --port 1066 --backlog 16
  python3 sock_server.py --port 1067 --limit 2
"""
import argparse
import socket
import threading

active = 0
lock = threading.Lock()


def serve(conn, addr, limit):
    global active
    with lock:
        if limit and active >= limit:
            conn.sendall(b"REJECT\n")
            conn.close()
            print("отказ  %s:%d, активно %d" % (addr[0], addr[1], active), flush=True)
            return
        active += 1
        print("принят %s:%d, активно %d" % (addr[0], addr[1], active), flush=True)

    try:
        conn.sendall(b"ACK\n")
        while conn.recv(1024):
            pass
    finally:
        with lock:
            active -= 1
            print("закрыт %s:%d, активно %d" % (addr[0], addr[1], active), flush=True)
        conn.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--backlog", type=int, default=16)
    parser.add_argument("--host", default="127.0.0.1")
    args = parser.parse_args()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((args.host, args.port))
    srv.listen(args.backlog)
    limit = args.limit or None
    print(
        "слушаю %s:%d, backlog %d, лимит %s"
        % (args.host, args.port, args.backlog, limit or "нет"),
        flush=True,
    )
    while True:
        conn, addr = srv.accept()
        threading.Thread(target=serve, args=(conn, addr, limit), daemon=True).start()


if __name__ == "__main__":
    main()