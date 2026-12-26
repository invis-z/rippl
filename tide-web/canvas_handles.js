(function (root) {
  "use strict";

  const { around, linesOf, snapMove, snapResize, distances, pick } = root.RipplPlacing;
  const EVERY_SIDE = [
    "top-left",
    "top-center",
    "top-right",
    "middle-left",
    "middle-right",
    "bottom-left",
    "bottom-center",
    "bottom-right",
  ];
  const ARROWS = {
    ArrowLeft: [-1, 0],
    ArrowRight: [1, 0],
    ArrowUp: [0, -1],
    ArrowDown: [0, 1],
  };

  function colour(name) {
    return `rgb(${getComputedStyle(document.querySelector(".v-application")).getPropertyValue(`--v-theme-${name}`)})`;
  }

  const CanvasHandles = {
    props: {
      size: { type: Object, required: true },
      scale: { type: Number, required: true },
      shapes: { type: Array, required: true },
      selected: { type: [String, Number], default: null },
      also: { type: Array, default: () => [] },
      guides: { type: Array, default: () => [] },
      distances: { type: Array, default: () => [] },
      twins: { type: Array, default: () => [] },
    },
    emits: ["select", "grab", "place"],
    setup(props, { emit }) {
      const host = Vue.ref(null);
      let stage = null;
      let marks = null;
      let box = null;
      let grips = null;
      let hovered = null;
      let measuring = false;
      let hits = { x: [], y: [] };
      let busy = false;
      let pressed = null;

      const shapeOf = (id) => props.shapes.find((shape) => shape.id === id) ?? null;
      const chosen = () => {
        const shapes = [props.selected, ...props.also].map(shapeOf).filter(Boolean);
        return shapes.length > 1
          ? { ...shapes[0], rect: around(shapes.map(({ rect }) => rect)), anchors: [], square: false,
              moves: shapes.some(({ moves }) => moves !== false) }
          : (shapes[0] ?? null);
      };
      const holds = (id) => id === props.selected || props.also.includes(id);
      const area = () => ({ x: 0, y: 0, width: props.size.width, height: props.size.height });

      function lines() {
        const whole = props.size.width * props.size.height * 0.9;
        const others = props.shapes.filter(
          ({ id, rect }) => !holds(id) && rect.width * rect.height < whole,
        );
        return linesOf(
          others.map(({ rect }) => rect),
          area(),
          props.guides,
        );
      }

      function addLine(points, stroke, extra = {}) {
        marks.add(new Konva.Line({ points, stroke, strokeWidth: 1, listening: false, ...extra }));
      }

      function addLabel(text, x, y, fill) {
        const label = new Konva.Label({ x, y, listening: false });
        label.add(new Konva.Tag({ fill, cornerRadius: 4 }));
        label.add(
          new Konva.Text({ text, fontFamily: "Roboto", fontSize: 11, padding: 3, fill: colour("on-primary") }),
        );
        const width = props.size.width * props.scale;
        const height = props.size.height * props.scale;
        label.x(Math.max(0, Math.min(width - label.width(), x)));
        label.y(Math.max(0, Math.min(height - label.height(), y)));
        marks.add(label);
      }

      function addOutline(rect, stroke, extra = {}) {
        const { scale } = props;
        marks.add(
          new Konva.Rect({
            x: rect.x * scale,
            y: rect.y * scale,
            width: rect.width * scale,
            height: rect.height * scale,
            stroke,
            strokeWidth: 1,
            listening: false,
            ...extra,
          }),
        );
      }

      function addDistance({ axis, from, to, at, label }, stroke) {
        const { scale } = props;
        const [start, end, side] = [from * scale, to * scale, at * scale];
        const middle = (start + end) / 2;
        if (axis === "x") {
          addLine([start, side, end, side], stroke);
          addLabel(label ?? String(Math.round(Math.abs(to - from))), middle - 8, side + 4, stroke);
        } else {
          addLine([side, start, side, end], stroke);
          addLabel(label ?? String(Math.round(Math.abs(to - from))), side + 4, middle - 8, stroke);
        }
      }

      function drawMarks() {
        const { scale, size } = props;
        const red = colour("guide");
        const blue = colour("selected");
        marks.destroyChildren();
        for (const { axis, at, label, quiet } of props.guides) {
          const place = at * scale;
          const points =
            axis === "x" ? [place, 0, place, size.height * scale] : [0, place, size.width * scale, place];
          addLine(points, red, { dash: [4, 4], opacity: quiet ? 0.35 : 0.9 });
          if (label && !quiet) {
            addLabel(label, axis === "x" ? place + 3 : 3, axis === "x" ? 3 : place + 3, red);
          }
        }
        for (const x of hits.x) {
          addLine([x * scale, 0, x * scale, size.height * scale], blue);
        }
        for (const y of hits.y) {
          addLine([0, y * scale, size.width * scale, y * scale], blue);
        }
        props.twins.forEach((rect) => addOutline(rect, blue, { dash: [3, 3], opacity: 0.7 }));
        const over = shapeOf(hovered);
        if (props.also.length > 0) {
          props.shapes.filter(({ id }) => holds(id)).forEach(({ rect }) => addOutline(rect, blue));
        }
        if (over && !holds(over.id)) {
          addOutline(over.rect, blue);
        }
        const from = chosen();
        if (measuring && from && over && !holds(over.id)) {
          distances(from.rect, over.rect).forEach((line) => addDistance(line, red));
        } else if (from) {
          props.distances.forEach((line) => addDistance(line, red));
        }
        marks.batchDraw();
      }

      function drawBox() {
        const shape = chosen();
        box.visible(shape !== null);
        grips.visible(shape !== null);
        if (shape && !busy) {
          const { rect } = shape;
          const { scale } = props;
          box.setAttrs({
            x: rect.x * scale,
            y: rect.y * scale,
            width: rect.width * scale,
            height: rect.height * scale,
            scaleX: 1,
            scaleY: 1,
            draggable: shape.moves !== false,
          });
          grips.enabledAnchors(shape.anchors ?? EVERY_SIDE);
          grips.keepRatio(shape.square === true);
          grips.borderDash(shape.moves === false ? [4, 4] : []);
          grips.forceUpdate();
        }
        grips.getLayer().batchDraw();
      }

      function draw() {
        if (stage) {
          stage.size({ width: props.size.width * props.scale, height: props.size.height * props.scale });
          drawBox();
          drawMarks();
        }
      }

      function pointer() {
        const { x, y } = stage.getPointerPosition();
        return { x: x / props.scale, y: y / props.scale };
      }

      function read() {
        const { scale } = props;
        return {
          x: box.x() / scale,
          y: box.y() / scale,
          width: (box.width() * box.scaleX()) / scale,
          height: (box.height() * box.scaleY()) / scale,
        };
      }

      function show({ rect, hits: found }) {
        const { scale } = props;
        hits = found;
        box.setAttrs({
          x: rect.x * scale,
          y: rect.y * scale,
          width: rect.width * scale,
          height: rect.height * scale,
          scaleX: 1,
          scaleY: 1,
        });
        emit("place", props.selected, rect);
        drawMarks();
      }

      function build() {
        stage = new Konva.Stage({ container: host.value, width: 1, height: 1 });
        const layer = new Konva.Layer();
        marks = new Konva.Layer({ listening: false });
        box = new Konva.Rect({ fill: "transparent" });
        grips = new Konva.Transformer({
          nodes: [box],
          rotateEnabled: false,
          flipEnabled: false,
          ignoreStroke: true,
          anchorSize: 9,
          anchorCornerRadius: 5,
          anchorFill: "#ffffff",
          anchorStroke: colour("selected"),
          borderStroke: colour("selected"),
        });
        layer.add(box, grips);
        stage.add(marks, layer);

        stage.on("pointerdown", (event) => {
          host.value.closest(".screen").focus();
          if (event.target.getParent() === grips) {
            return;
          }
          const place = pointer();
          const id = pick(props.shapes, place, props.selected, false);
          const adding = event.evt.shiftKey;
          pressed = { id, again: id !== null && holds(id) && !adding, place };
          if (pressed.again) {
            return;
          }
          emit("select", id, { adding });
          if (id !== null && !adding) {
            Vue.nextTick(() => {
              drawBox();
              if (pressed && box.draggable()) {
                box.startDrag(event);
              }
            });
          }
        });
        stage.on("pointerup", () => {
          if (pressed?.again && !busy) {
            const alone = props.also.length > 0;
            emit("select", alone ? pressed.id : pick(props.shapes, pressed.place, props.selected, true), { alone });
          }
          pressed = null;
        });
        stage.on("pointermove", (event) => {
          measuring = event.evt.altKey;
          const next = busy ? null : pick(props.shapes, pointer(), null, false);
          if (next !== hovered || measuring) {
            hovered = next;
            drawMarks();
          }
        });
        stage.on("pointerleave", () => {
          hovered = null;
          measuring = false;
          drawMarks();
        });
        box.on("dragstart transformstart", () => {
          busy = true;
          emit("grab", props.selected);
        });
        box.on("dragmove", (event) => {
          const free = event.evt?.ctrlKey || event.evt?.metaKey;
          show(snapMove(read(), lines(), free ? 0 : undefined));
        });
        box.on("transform", (event) => {
          const anchor = grips.getActiveAnchor() ?? "";
          const sides = {
            left: anchor.includes("left"),
            right: anchor.includes("right"),
            top: anchor.includes("top"),
            bottom: anchor.includes("bottom"),
          };
          const free = event.evt?.ctrlKey || chosen()?.square;
          const found = snapResize(read(), sides, lines(), free ? 0 : undefined);
          if (chosen()?.square) {
            const side = Math.max(found.rect.width, found.rect.height);
            Object.assign(found.rect, { width: side, height: side });
          }
          show(found);
        });
        box.on("dragend transformend", () => {
          busy = false;
          hits = { x: [], y: [] };
          draw();
        });
      }

      function key(event) {
        const step = ARROWS[event.key];
        const shape = chosen();
        if (!shape) {
          return;
        }
        if (event.key === "Escape") {
          emit("select", null);
        } else if (step && shape.moves !== false) {
          const far = event.shiftKey ? 10 : 1;
          emit("place", shape.id, {
            ...shape.rect,
            x: shape.rect.x + step[0] * far,
            y: shape.rect.y + step[1] * far,
          });
        } else {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
      }

      Vue.onMounted(() => {
        build();
        draw();
        host.value.closest(".screen").addEventListener("keydown", key, true);
      });
      Vue.onBeforeUnmount(() => {
        host.value.closest(".screen")?.removeEventListener("keydown", key, true);
        stage.destroy();
        stage = null;
      });
      Vue.watch(
        () => [props.scale, props.shapes, props.selected, props.also, props.guides, props.distances, props.twins],
        draw,
        { flush: "post" },
      );
      return { host };
    },
    template: `<div ref="host" class="handles"></div>`,
  };

  root.RipplPage.parts.CanvasHandles = CanvasHandles;
})(globalThis);
