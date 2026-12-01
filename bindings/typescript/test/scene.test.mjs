import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { test } from "node:test";
import { CallError, loadNocturne, SceneError } from "../dist/index.js";

// Expectations ported from tests/consumer/scene.c.
const source = await readFile(new URL("../dist/nocturne.wasm", import.meta.url));
const size = { columns: 40, rows: 8 };
const build = [
  { op: "define", path: "/n", value: 3 }, { op: "define", path: "/name", value: "lamp" },
  { op: "panel", id: "root", fill: "#101319" }, { op: "box", id: "col", parent: "root", kind: "column" },
  { op: "label", id: "title", parent: "col", text: { expression: { concat: ["name=", { path: "/name" }] } }, foreground: "#71c2bc" },
  { op: "progress", id: "bar", parent: "col", value: { expression: { multiply: [{ path: "/n" }, 10] } }, maximum: 100,
    filled: { foreground: "#ffffff" } },
  { op: "checkbox", id: "check", parent: "col", label: "go", checked: false },
];

function rowText(frame, y) {
  let line = "";
  for (let x = 0; x < frame.size.columns; x++) line += frame.cell({ x, y }).glyph || " ";
  return line;
}
const observe = scene => JSON.stringify(scene.info()) + scene.snapshot() +
  Array.from({ length: size.rows }, (_, y) => rowText(scene.render(size), y)).join("\n");

test("a scene runs JSON commands as transactions, explains failures and renders", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    scene.command(build);
    assert.equal(scene.error, "");
    assert.match(rowText(scene.render(size), 0), /name=lamp/);
    scene.command('{"op":"set","path":"/name","value":"moth"}');
    const frame = scene.render(size);
    assert.match(rowText(frame, 0), /name=moth/);
    assert.equal(scene.info().values["/n"], 3);

    const before = observe(scene);
    assert.throws(() => scene.command([{ op: "label", id: "title", text: "replaced" }, { op: "remove", id: "bar" },
      { op: "set", path: "/missing", value: 1 }]), error => {
      assert.ok(error instanceof SceneError);
      assert.match(error.explanation, /^\$\[2\]\.path/);
      return true;
    });
    assert.match(scene.error, /^\$\[2\]\.path/);
    assert.equal(observe(scene), before);
    // A frame expires when the scene changes.
    assert.throws(() => frame.cell({ x: 0, y: 0 }), { nativeName: "NT_RESULT_STALE_REFERENCE" });

    const snapshot = scene.snapshot();
    scene.command({ op: "set", path: "/n", value: 9 });
    assert.equal(scene.info().values["/n"], 9);
    scene.restore(snapshot);
    assert.equal(scene.info().values["/n"], 3);
    scene.advance(250000n);
    assert.equal(scene.time, 250000n);
    // A trigger counts checkbox changes delivered through dispatch.
    scene.command([{ op: "define", path: "/clicks" }, { op: "trigger", id: 1, source: "/n", threshold: 0,
      event: "/element/check/checkbox-changed", target: "/clicks", action: "increment", value: 1 }]);
    scene.render(size);
    const click = { pointer: 1n, at: { x: 1, y: 2 }, button: 1 };
    scene.dispatch(260000n, { kind: "pointerDown", ...click, pressed: 1 });
    scene.dispatch(260100n, { kind: "pointerUp", ...click, pressed: 0 });
    assert.equal(scene.info().values["/clicks"], 1);
    assert.match(rowText(scene.render(size), 2), /\[x\] go/);
    assert.match(JSON.stringify(scene.help()), /"label"/);
  } finally {
    scene.close();
  }
  assert.throws(() => scene.command("{}"), { nativeName: "NT_RESULT_STALE_REFERENCE" });
});

test("TypeScript ops realize elements, compose commands, fail with a location and roll back", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    scene.command(build);
    let calls = 0;
    scene.registerOp({ name: "flaky", help: "A label that can refuse.", kind: "element",
      fields: [{ name: "fail", type: "boolean", help: "Reject this realization." }, { name: "text", type: "string" }],
      apply(context, args) {
        calls++;
        if (args.get("fail").bool()) context.fail("fail", "Asked to fail");
        context.label(args.get("text").text(), { foreground: [200, 200, 200, 255], background: [0, 0, 0, 255] });
      } });
    scene.command({ op: "flaky", id: "f", parent: "col", text: "steady" });
    assert.equal(calls, 1);
    assert.match(rowText(scene.render(size), 3), /steady/);
    const before = observe(scene);
    assert.throws(() => scene.command([{ op: "set", path: "/n", value: 9 }, { op: "label", id: "title", text: "gone" },
      { op: "flaky", id: "f", fail: true }]), error => error instanceof SceneError && /^element f\.fail/.test(error.explanation));
    assert.equal(observe(scene), before);

    scene.registerOp({ name: "bump", help: "Add to a value.",
      fields: [{ name: "path", type: "path", required: true }, { name: "by", type: "number", dynamic: true, fallback: "1" }],
      apply(context, args) {
        const path = args.get("path").text();
        context.command({ op: "set", path, expression: { add: [{ path }, args.get("by").number()] } });
      } });
    scene.command({ op: "bump", path: "/n" });
    assert.equal(scene.info().values["/n"], 4);
    scene.command({ op: "bump", path: "/n", by: { expression: { subtract: [{ path: "/n" }, 1] } } });
    assert.equal(scene.info().values["/n"], 7);
    // The bar would exceed its maximum: the whole command is refused.
    assert.throws(() => scene.command({ op: "bump", path: "/n", by: 5 }), error => /^element bar/.test(error.explanation));
    assert.equal(scene.info().values["/n"], 7);
    // A thrown cause is reported with the refusal.
    scene.registerOp({ name: "broken", apply() { throw new RangeError("no"); } });
    assert.throws(() => scene.command({ op: "broken" }), error => error instanceof CallError
      && error.native instanceof SceneError && error.callbacks[0].phase === "sceneOp");
    assert.match(JSON.stringify(scene.help()), /"bump"/);
    const live = sdk.raw.liveCallbacks;
    scene.command({ op: "remove", id: "f" });
    scene.unregisterOp("flaky");
    assert.equal(sdk.raw.liveCallbacks, live - 1);
    assert.throws(() => scene.command({ op: "flaky", id: "g" }), SceneError);
  } finally {
    scene.close();
  }
  assert.equal(sdk.raw.liveCallbacks, 0);
});

test("named paint hook and digits ink callbacks from TypeScript drive scene elements", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    scene.registerCallback({ name: "shout", kind: "paintHook", help: "Upper-case every glyph.",
      hook: { glyph: cell => ({ glyph: cell.glyph.toUpperCase(), style: { ...cell.style, foreground: [255, 0, 0, 255] } }) } });
    let inked = 0;
    scene.registerCallback({ name: "blue", kind: "digitsInk", ink: { color() { inked++; return [0, 0, 255, 255]; } } });
    scene.command([{ op: "box", id: "col", kind: "column" },
      // A scene field left out reads as zero: give the label an opaque ink.
      { op: "label", id: "hi", parent: "col", text: "quiet", foreground: "#c8c8c8", paintHook: "shout" },
      // The blocks face has a fixed slot; a segments face would fill the column and leave the label no rows.
      { op: "digits", id: "d", parent: "col", value: 8, face: "blocks", foreground: "#ffffff", ink: "blue" }]);
    const frame = scene.render({ columns: 10, rows: 6 });
    assert.equal(rowText(frame, 0).trimEnd(), "QUIET");
    assert.deepEqual(frame.cell({ x: 0, y: 0 }).style.foreground, [255, 0, 0, 255]);
    assert.ok(inked > 0);
    assert.deepEqual(frame.cell({ x: 1, y: 1 }).style.foreground, [0, 0, 255, 255]);
    const help = JSON.stringify(scene.help());
    assert.match(help, /shout/);
    assert.match(help, /Upper-case every glyph/);
    scene.registerCallback({ name: "angry", kind: "paintHook", hook: { glyph() { throw new Error("hook failed"); } } });
    scene.command({ op: "label", id: "hi", paintHook: "angry" });
    assert.throws(() => scene.render({ columns: 10, rows: 6 }), error => error instanceof CallError
      && error.callbacks[0].phase === "paintHook");
  } finally {
    scene.close();
  }
});

test("TypeScript ops validate in check, emit events in collect and keep state through save and load", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    const calls = { apply: 0, check: 0, collect: 0, save: 0, load: 0 };
    let counter = 0;
    scene.registerOp({ name: "meter", kind: "element",
      fields: [{ name: "low", type: "number" }, { name: "high", type: "number" }],
      apply(context, args) {
        calls.apply++;
        context.label(`${args.get("low").number()}..${args.get("high").number()}`, { foreground: [255, 255, 255, 255], background: [0, 0, 0, 255] });
      },
      collect(context) {
        calls.collect++;
        context.emit("tick", ++counter, { at: Number(context.time) });
      },
      save() { calls.save++; return { counter }; },
      load(context, state) { calls.load++; counter = state.counter; },
    });
    // The scene runs check for command and resource ops; element ops validate in apply.
    scene.registerOp({ name: "range", fields: [{ name: "low", type: "number" }, { name: "high", type: "number" }],
      check(context, args) {
        calls.check++;
        if (args.get("low").number() > args.get("high").number()) context.fail("low", "low above high");
      },
      apply(context, args) {
        calls.apply++;
        context.command({ op: "meter", id: "m", low: args.get("low").number(), high: args.get("high").number() });
      },
    });
    scene.command({ op: "range", low: 1, high: 2 });
    assert.deepEqual([calls.check, calls.apply], [1, 2]);
    assert.match(rowText(scene.render(size), 0), /1\.\.2/);
    assert.throws(() => scene.command({ op: "range", low: 5, high: 2 }), error => /^\$\.low/.test(error.explanation)
      && /low above high/.test(error.explanation));
    assert.equal(calls.apply, 2);
    scene.advance(100000n);
    // A freshly realized element is collected from the next dispatch or advance on.
    scene.dispatch(100001n, { kind: "key", code: 65 });
    assert.ok(calls.collect >= 1);
    const delivered = scene.info().intents.filter(intent => intent.event === "/element/m/tick");
    assert.ok(delivered.length >= 1 && delivered[0].value === 1);
    const snapshot = scene.snapshot();
    assert.ok(calls.save >= 1);
    assert.match(snapshot, /"counter"/);
    const saved = counter;
    counter = 99;
    scene.restore(snapshot);
    assert.ok(calls.load >= 1);
    assert.equal(counter, saved);
    const live = sdk.raw.liveCallbacks;
    scene.command({ op: "remove", id: "m" });
    scene.unregisterOp("meter");
    scene.unregisterOp("range");
    assert.equal(sdk.raw.liveCallbacks, live - 6);
  } finally {
    scene.close();
  }
});

test("a translating op reads authored fields, the authored time and the trial's elements", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    let seen = [];
    scene.registerOp({ name: "tally", fields: [{ name: "id", type: "integer", required: true }, { name: "n", type: "integer" }],
      apply(context, args) {
        const id = `t-${args.get("id").integer()}`;
        let text = "0";
        try {
          const authored = context.authored(id);
          assert.equal(authored.op, "label");
          text = authored.fields.text;
        } catch (error) {
          if (error.nativeName === undefined) throw error;
        }
        context.command({ op: "label", id, parent: "root", foreground: "#ffffff", text: String(Number(text) + Number(args.get("n").integer())) });
        seen = context.elements().filter(element => element.op === "label").map(element => element.id);
      } });
    let stamps = [];
    scene.registerOp({ name: "stamp", kind: "element", apply(context) {
      stamps.push(context.authoredTime);
      context.label("s", { foreground: [255, 255, 255, 255], background: [0, 0, 0, 255] });
    } });
    scene.command({ op: "box", id: "root", kind: "column" });
    scene.command({ op: "tally", id: 1, n: 3 });
    scene.command([{ op: "tally", id: 1, n: 4 }, { op: "tally", id: 2, n: 5 }]);
    assert.deepEqual(seen, ["t-1", "t-2"]);
    const text = rows => Array.from({ length: 8 }, (_, y) => rowText(rows, y)).join("\n");
    assert.match(text(scene.render(size)), /7/);
    assert.match(text(scene.render(size)), /5/);
    assert.throws(() => scene.command([{ op: "tally", id: 1, n: 10 }, { op: "set", path: "/missing", value: 1 }]));
    scene.command({ op: "tally", id: 1, n: 1 });
    assert.match(text(scene.render(size)), /8/);
    scene.advance(5000n);
    scene.command({ op: "stamp", id: "s", parent: "root" });
    assert.equal(stamps.at(-1), 5000n);
  } finally {
    scene.close();
  }
});

// Component packs (docs/PACKS.md), after tests/consumer/scene_pack.c.
const pack = { format: "nocturne.pack.v1", name: "binding-test", title: "Binding test", version: "1", description: "One label.",
  components: [{ name: "word", title: "Word", description: "A word.", size: [10, 1], params: { text: { default: "night" } },
    commands: [{ op: "label", id: "$id", text: "$(text)", foreground: "$bright" }] }] };

test("a scene registers a pack, expands a component and places it in two palettes", async () => {
  const sdk = await loadNocturne(source);
  const scene = sdk.createScene();
  try {
    assert.throws(() => scene.registerPack({ format: "nocturne.pack.v0" }), error => {
      assert.ok(error instanceof SceneError);
      assert.match(error.explanation, /^\$\.format/);
      return true;
    });
    scene.registerPack(pack);
    assert.deepEqual(scene.help().packs.map(entry => entry.name), ["binding-test"]);
    const expanded = scene.expand({ pack: "binding-test", component: "word", id: "w", palette: "ember" });
    assert.equal(expanded.root, "w");
    assert.equal(expanded.commands[0].text, "night");
    const inks = [];
    for (const palette of ["ember", "frost"]) {
      scene.command([{ op: "reset" }, { op: "place", pack: "binding-test", component: "word", id: "w", palette, params: { text: "dawn" } }]);
      const frame = scene.render(size);
      assert.match(rowText(frame, 0), /^dawn/);
      inks.push(JSON.stringify(frame.cell({ x: 0, y: 0 }).style.foreground));
    }
    assert.notEqual(inks[0], inks[1]);
    scene.unregisterPack("binding-test");
    assert.throws(() => scene.unregisterPack("binding-test"));
    assert.throws(() => scene.command({ op: "place", pack: "binding-test", component: "word", id: "v" }), /\$\.pack/);
  } finally {
    scene.close();
  }
});
