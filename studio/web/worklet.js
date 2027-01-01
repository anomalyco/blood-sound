// Recorder: turns the mic into numbered blocks of mono samples.
// Every block carries the context frame of its first sample, so the page can line a take up with the song.
const BLOCK = 2048;

class Recorder extends AudioWorkletProcessor {
  constructor() {
    super();
    this.block = new Float32Array(BLOCK);
    this.fill = 0;
    this.start = 0;
    this.peak = 0;
    this.stopping = false;
    this.finished = false;
    this.port.onmessage = (event) => {
      const said = event.data;
      if (said === "stop" || (said && said.type === "stop")) this.stopping = true;
    };
  }

  flush() {
    if (this.fill === 0) return;
    const samples = this.fill === BLOCK ? this.block : this.block.slice(0, this.fill);
    this.port.postMessage({ type: "block", frame: this.start, samples, peak: this.peak }, [samples.buffer]);
    this.block = new Float32Array(BLOCK);
    this.fill = 0;
    this.peak = 0;
  }

  process(inputs) {
    if (this.finished) return false;
    if (this.stopping) {
      this.finished = true;
      this.flush();
      this.port.postMessage({ type: "done" });
      return false;
    }
    const input = inputs[0];
    const mic = input && input[0];
    const size = mic ? mic.length : 128;
    for (let i = 0; i < size; i++) {
      if (this.fill === 0) this.start = currentFrame + i;
      const x = mic ? mic[i] : 0;
      const level = x < 0 ? -x : x;
      if (level > this.peak) this.peak = level;
      this.block[this.fill++] = x;
      if (this.fill === BLOCK) this.flush();
    }
    return true;
  }
}

registerProcessor("recorder", Recorder);