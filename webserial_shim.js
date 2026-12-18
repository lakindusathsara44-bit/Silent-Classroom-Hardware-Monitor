/*
 * Web Serial shim for the Python host.
 *
 * The original dashboard talks to the Arduino through navigator.serial
 * (Web Serial API). This shim provides the same API surface, but forwards
 * the bytes to the Python server over HTTP (writes) and Server-Sent Events
 * (reads). The dashboard's own HTML, CSS and JavaScript are not changed.
 */
(function () {
  'use strict';
  if (navigator.serial) return;

  var encoder = new TextEncoder();
  var events = null;
  var activePort = null;

  function ensureEvents() {
    if (events) return;
    events = new EventSource('/events');
    events.onmessage = function (ev) {
      var msg = JSON.parse(ev.data);
      var port = activePort;
      if (!port || !port._controller) return;
      if (typeof msg.t === 'string') {
        port._controller.enqueue(encoder.encode(msg.t));
      }
      if (msg.closed) port._closeReadable();
    };
  }

  function FakePort() {
    var self = this;
    this._controller = null;
    this.readable = new ReadableStream({
      start: function (controller) { self._controller = controller; }
    });
    this.writable = new WritableStream({
      write: async function (chunk) {
        var r = await fetch('/write', { method: 'POST', body: chunk });
        if (!r.ok) throw new Error(await r.text());
      }
    });
  }

  FakePort.prototype._closeReadable = function () {
    if (this._controller) {
      try { this._controller.close(); } catch (e) { /* already closed */ }
      this._controller = null;
    }
  };

  FakePort.prototype.open = async function (options) {
    var r = await fetch('/open', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ baud: options.baudRate })
    });
    if (!r.ok) throw new Error(await r.text());
    ensureEvents();
  };

  FakePort.prototype.close = async function () {
    await fetch('/close', { method: 'POST' });
    this._closeReadable();
  };

  var serial = {
    requestPort: async function () {
      if (activePort) activePort._closeReadable();
      activePort = new FakePort();
      return activePort;
    }
  };

  Object.defineProperty(navigator, 'serial', { value: serial, configurable: true });
})();
