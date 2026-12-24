(function (root) {
  "use strict";

  const { Preview, SCREENS } = root.RipplPreviewHost;
  const MOST_STEP_MS = 100;
  class Frame {
    constructor(preview, portrait) {
      this.preview = preview;
      this.portrait = portrait;
      this.canvases = {};
    }

    draw() {
      const canvases = Object.values(this.canvases).filter(Boolean);
      if (canvases.length === 0) {
        return;
      }
      const { width, height, pixels } = this.preview.frame();
      const image = new ImageData(new Uint8ClampedArray(pixels), width, height);
      for (const canvas of canvases) {
        if (canvas.width !== width || canvas.height !== height) {
          canvas.width = width;
          canvas.height = height;
        }
        canvas.getContext("2d").putImageData(image, 0, 0);
      }
    }
  }

  class Stage {
    static async create() {
      const previews = [await Preview.create(), await Preview.create()];
      return new Stage(previews.map((preview, index) => new Frame(preview, index === 1)));
    }

    constructor(frames) {
      this.frames = frames;
      this.choices = null;
      this.worn = false;
      this.listeners = [];
      this.last = 0;
      this.asked = 0;
    }

    show(choices) {
      this.choices = choices;
      this.worn = true;
      for (const { preview, portrait } of this.frames) {
        this.worn = preview.start({ portrait, ...choices }) && this.worn;
        preview.settle();
      }
      return this.worn;
    }

    wear(bytes) {
      const live = this.worn && this.frames.every(({ preview }) => preview.change(bytes));
      if (live || !this.choices) {
        return true;
      }
      this.frames.forEach(({ preview }) => preview.wear(bytes));
      return this.show(this.choices);
    }

    get onScene() {
      const key = { playing: "now_playing_scene", home: "home_scene" }[this.choices?.screen];
      const { title } = SCREENS[this.choices?.screen] ?? {};
      return key && this.frames.every(({ preview }) => preview.title() === title) ? key : null;
    }

    onFrame(listener) {
      this.listeners.push(listener);
      return () => {
        this.listeners = this.listeners.filter((other) => other !== listener);
      };
    }

    pause() {
      cancelAnimationFrame(this.asked);
    }

    run() {
      this.pause();
      const tick = (now) => {
        const elapsed = Math.min(now - this.last, MOST_STEP_MS);
        this.last = now;
        for (const frame of this.frames) {
          frame.preview.advance(elapsed);
          frame.draw();
        }
        this.listeners.forEach((listener) => listener());
        this.asked = requestAnimationFrame(tick);
      };
      this.last = performance.now();
      this.asked = requestAnimationFrame(tick);
    }
  }

  root.RipplStage = Stage;
})(globalThis);
