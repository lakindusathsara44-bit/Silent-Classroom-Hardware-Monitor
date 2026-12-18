#!/usr/bin/env python3
"""Silent Classroom Hardware Monitor - Python host.

Serves the original dashboard page (index.html) unchanged, with a small
Web Serial shim injected, and bridges the page's serial traffic to a real
USB serial port using pyserial.

Requirements:  pip install pyserial
Usage:         python server.py                 (auto-detects an Arduino)
               python server.py --port COM3     (Windows)
               python server.py --port /dev/ttyACM0   (Linux)
Then open http://127.0.0.1:8000/ in Chrome or Edge and press CONNECT ARDUINO.

The alarm timing, threshold logic and physical LED/buzzer outputs run on the
Arduino firmware, not here. This host only relays the protocol:
  Browser -> Arduino: MODE,WEB | MODE,FIXED | TH,<adc> | RESET | SILENCE
  Arduino -> Browser: SCI,<adc> | STATE,0/1 | TIMER,<s> | ALARM,0/1 |
                      BUZZER,0/1 | CFG,<WEB|FIXED>,<th> | ACK,<cmd>,<value>
"""

import argparse
import json
import pathlib
import queue
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import serial
from serial.tools import list_ports

HERE = pathlib.Path(__file__).resolve().parent
PAGE = (HERE.parent / "index.html").read_bytes()
SHIM = (HERE / "webserial_shim.js").read_bytes()
ARDUINO_VIDS = {0x2341, 0x1A86}  # Arduino, and CH340 clone boards


def find_arduino():
    for info in list_ports.comports():
        if info.vid in ARDUINO_VIDS or "arduino" in (info.description or "").lower():
            return info.device
    return None


class SerialBridge:
    def __init__(self, port_name, baud):
        self.port_name = port_name
        self.baud = baud
        self.ser = None
        self.lock = threading.Lock()
        self.clients = set()
        self.clients_lock = threading.Lock()
        threading.Thread(target=self._reader, daemon=True).start()

    def broadcast(self, message):
        with self.clients_lock:
            for q in list(self.clients):
                q.put(message)

    def open(self, baud):
        with self.lock:
            if self.ser and self.ser.is_open:
                if self.ser.baudrate == baud:
                    return
                self.ser.close()
            self.ser = serial.Serial(self.port_name, baud, timeout=0.05)
            self.baud = baud

    def close(self):
        with self.lock:
            if self.ser:
                self.ser.close()
                self.ser = None

    def write(self, data):
        with self.lock:
            if not self.ser or not self.ser.is_open:
                raise IOError("Serial port is not open")
            self.ser.write(data)

    def _reader(self):
        while True:
            with self.lock:
                ser = self.ser
            if ser is None or not ser.is_open:
                time.sleep(0.05)
                continue
            try:
                data = ser.read(ser.in_waiting or 1)
            except (serial.SerialException, OSError) as exc:
                with self.lock:
                    if self.ser is ser:
                        self.ser = None
                try:
                    ser.close()
                except Exception:
                    pass
                self.broadcast({"closed": True, "error": str(exc)})
                continue
            if data:
                self.broadcast({"t": data.decode("utf-8", errors="replace")})


class Handler(BaseHTTPRequestHandler):
    bridge = None  # set in main()

    def log_message(self, fmt, *args):
        pass  # keep the console quiet; the dashboard polls nothing

    def _send(self, status, ctype=None, body=b""):
        self.send_response(status)
        if ctype:
            self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if body:
            self.wfile.write(body)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            page = PAGE.replace(
                b"<head>",
                b'<head>\n<script src="/webserial-shim.js"></script>',
                1,
            )
            self._send(200, "text/html; charset=utf-8", page)
        elif self.path == "/webserial-shim.js":
            self._send(200, "application/javascript; charset=utf-8", SHIM)
        elif self.path == "/events":
            self._events()
        else:
            self._send(404, "text/plain; charset=utf-8", b"Not found")

    def _events(self):
        q = queue.Queue()
        with self.bridge.clients_lock:
            self.bridge.clients.add(q)
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        try:
            while True:
                try:
                    message = q.get(timeout=15)
                except queue.Empty:
                    self.wfile.write(b": ping\n\n")
                    self.wfile.flush()
                    continue
                self.wfile.write(b"data: " + json.dumps(message).encode() + b"\n\n")
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            pass
        finally:
            with self.bridge.clients_lock:
                self.bridge.clients.discard(q)

    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length) if length else b""
        try:
            if self.path == "/open":
                baud = int(json.loads(body or b"{}").get("baud", 115200))
                self.bridge.open(baud)
                self._send(204)
            elif self.path == "/close":
                self.bridge.close()
                self._send(204)
            elif self.path == "/write":
                self.bridge.write(body)
                self._send(204)
            else:
                self._send(404, "text/plain; charset=utf-8", b"Not found")
        except Exception as exc:
            self._send(500, "text/plain; charset=utf-8", str(exc).encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description="Silent Classroom Hardware Monitor host")
    parser.add_argument("--port", help="serial port, e.g. COM3 or /dev/ttyACM0")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--http-port", type=int, default=8000)
    args = parser.parse_args()

    port_name = args.port or find_arduino()
    if not port_name:
        print("No Arduino found. Available ports:")
        for info in list_ports.comports():
            print(f"  {info.device}  {info.description}")
        print("Run again with --port <name>.")
        sys.exit(1)

    Handler.bridge = SerialBridge(port_name, args.baud)
    server = ThreadingHTTPServer((args.host, args.http_port), Handler)
    print(f"Serial port: {port_name}")
    print(f"Open http://{args.host}:{args.http_port}/ in Chrome or Edge, then press CONNECT ARDUINO.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
        Handler.bridge.close()


if __name__ == "__main__":
    main()
