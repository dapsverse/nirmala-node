// Serial log reader for the kiosk. The kiosk writes its console at 57600 baud (RELAY_LINK_BAUD, shared with the relay controller),
// but ESP Web Tools' own Logs window is fixed at 115200, so the application log shows up as garbage there. This panel opens the port at the right speed.
export const LOG_BAUDS = [57600, 115200];
const MAX_CHARS = 400000;

export class SerialConsole {
  constructor({ onText, onState }) { this.onText = onText; this.onState = onState; this.port = null; this.reader = null; this.text = ''; this.open = false; }

  async connect(baudRate) {
    if (this.open) return;
    const port = await navigator.serial.requestPort();
    await port.open({ baudRate, bufferSize: 16384 });
    this.port = port; this.open = true; this.baud = baudRate;
    this.onState(true);
    this.#loop();
  }

  async #loop() {
    const decoder = new TextDecoder('utf-8', { fatal: false });
    try {
      while (this.open && this.port?.readable) {
        this.reader = this.port.readable.getReader();
        try {
          for (;;) {
            const { value, done } = await this.reader.read();
            if (done) break;
            if (value) this.#push(decoder.decode(value, { stream: true }));
          }
        } catch (error) {
          // Framing and overrun errors end this stream; the port then offers a new one.
          if (!this.open) break;
        } finally { this.reader.releaseLock(); this.reader = null; }
      }
    } finally { await this.disconnect(); }
  }

  #push(chunk) {
    const clean = chunk.replace(/\r\n?/g, '\n').replace(/[\u0000-\u0008\u000b-\u001f\u007f\ufffd]/g, '');
    if (!clean) return;
    this.text += clean;
    if (this.text.length > MAX_CHARS) this.text = this.text.slice(-MAX_CHARS);
    this.onText(this.text);
  }

  async reset() {                                   // the same RTS pulse esptool uses: EN low, then high
    if (!this.port) return;
    await this.port.setSignals({ dataTerminalReady: false, requestToSend: true });
    await new Promise((resolve) => setTimeout(resolve, 120));
    await this.port.setSignals({ dataTerminalReady: false, requestToSend: false });
  }

  clear() { this.text = ''; this.onText(''); }

  async disconnect() {
    if (!this.open && !this.port) return;
    this.open = false;
    try { await this.reader?.cancel(); } catch { /* already closed */ }
    try { await this.port?.close(); } catch { /* already closed or in use */ }
    this.port = null;
    this.onState(false);
  }
}
