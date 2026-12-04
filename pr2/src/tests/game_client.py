#!/usr/bin/env python3
"""Client for the guess_word game (port 1066).

Usage: python3 game_client.py <name> <letters> [host] [port]

Sends the letters one by one and prints the whole dialogue. The name is
only used in the output, so two clients in one terminal stay readable.
"""
import socket
import sys
import time

name = sys.argv[1] if len(sys.argv) > 1 else "client"
letters = sys.argv[2] if len(sys.argv) > 2 else "gren"
host = sys.argv[3] if len(sys.argv) > 3 else "127.0.0.1"
port = int(sys.argv[4]) if len(sys.argv) > 4 else 1066

sock = socket.create_connection((host, port), timeout=5)
sock.settimeout(5)
print("[%s] connected to %s:%d" % (name, host, port))

buf = sock.recv(1024)                     # the greeting and the first board
print("[%s] %s" % (name, buf.decode(errors="replace").rstrip()))

for letter in letters:
    print("[%s] > %s" % (name, letter))
    sock.sendall((letter + "\n").encode())
    time.sleep(0.2)
    answer = sock.recv(1024)
    print("[%s] %s" % (name, answer.decode(errors="replace").rstrip()))
    if b"You won" in answer or b"You lost" in answer:
        break

sock.close()
print("[%s] connection closed" % name)
