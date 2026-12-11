# Test server for TcpSocketPlugin (see README.md). Listens on 127.0.0.1:47001-47004 and [::1]:47001.
import socket, threading, sys
BURST = b"AAAA" + b"BBBB" + b"CCCC" + bytes(i % 251 for i in range(4 * 1024 * 1024))
SINK_TOTAL = 8 * 1024 * 1024
def serve(port, handler, host="127.0.0.1"):
    s = socket.socket(socket.AF_INET6 if ":" in host else socket.AF_INET); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if ":" in host: s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 1)
    s.bind((host, port)); s.listen(8)
    while True:
        c, _ = s.accept()
        threading.Thread(target=handler, args=(c,), daemon=True).start()
def echo(c):
    while True:
        d = c.recv(65536)
        if not d: break
        c.sendall(d)
    c.close()
def burst(c):
    c.sendall(BURST); c.close()
def sink(c):
    got = bytearray()
    while len(got) < SINK_TOTAL:
        d = c.recv(1 << 20)
        if not d: break
        got += d
    ok = bytes(got) == bytes(i % 239 for i in range(SINK_TOTAL))
    c.sendall((b"OK" if ok else b"NO") + len(got).to_bytes(8, "little"))
    c.recv(1); c.close()
def cyr(c):
    # client sends [int32 LE byte length][UTF-8 string]; we reply [int32 len][UTF-8 upper()] + [int32 char count]
    def readn(n):
        b = b""
        while len(b) < n:
            d = c.recv(n - len(b))
            if not d: raise EOFError
            b += d
        return b
    n = int.from_bytes(readn(4), "little")
    text = readn(n).decode("utf-8")
    print("cyr server got", n, "bytes:", text, flush=True)
    up = text.upper().encode("utf-8")
    c.sendall(len(up).to_bytes(4, "little") + up + len(text).to_bytes(4, "little"))
    c.recv(1); c.close()
for port, h in ((47001, echo), (47002, burst), (47003, sink), (47004, cyr)):
    threading.Thread(target=serve, args=(port, h), daemon=True).start()
threading.Thread(target=serve, args=(47001, echo, "::1"), daemon=True).start()   # IPv6 echo
print("ready", flush=True)
threading.Event().wait()
