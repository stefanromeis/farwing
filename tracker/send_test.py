"""Testsender für den UDP-Empfänger im Spiel – ohne Kamera.

Schickt 20 s lang sanfte Kurven, Nicken und ab und zu Flügelschläge an 127.0.0.1:7777.
Aufruf:  python3 tracker/send_test.py
"""
import json, math, socket, time

ADDR = ("127.0.0.1", 7777)
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
t0 = time.time()
while (t := time.time() - t0) < 20:
    msg = {
        "pitch": round(0.3 * math.sin(t * 0.5), 3),
        "turn": round(0.6 * math.sin(t * 0.3), 3),
        "look": 0.0,
        "flap": 1.0 if (t % 6) < 1.0 else 0.0,
        "tuck": 0.0,
        "head": True,
        "arms": False,
    }
    sock.sendto(json.dumps(msg).encode(), ADDR)
    time.sleep(1 / 30)
print("fertig")
