import type { CallbackFailure, Cell, Color, Frame, Motion, Paint, Point, Size, Style, Utf8 } from "./index.js";
import type { RawAPI, RawArena, RawCallbackFrame, RawCallbacks } from "./raw.js";
import { digitsInkRecord, type DigitsInk } from "./charts.js";
import { paintHookRecord, readByteView, Registration, type HookHost, type HookPhase, type PaintHook } from "./hooks.js";
import { cString } from "./skin.js";
import { writeEvent, type HostEvent } from "./native.js";
import { nativeCellPoint, nativeField, nativeSize, pointerSlot, readCellStyle, readRGBA, setNativeField, toU32,
  toU64, writeCellStyle, writeNativeSize } from "./native.js";

/* The JSON scene layer (<nocturne/scene.h>): a retained scene driven by
 * JSON commands, with ops and named callbacks supplied from TypeScript. */

export const sceneFieldTypes = ["number", "integer", "boolean", "string", "choice", "color", "glyph", "element", "path",
  "json", "object", "expression", "condition", "command", "callback", "map", "tuple", "resource"] as const;
export type SceneFieldType = typeof sceneFieldTypes[number];

/** One field of an op's table. Giving minimum or maximum bounds the value. */
export interface SceneField {
  readonly name: string;
  readonly type: SceneFieldType;
  readonly required?: boolean;
  /** An array of items of the type. */
  readonly list?: boolean;
  /** Command ops: also {"expression": E}, evaluated once. */
  readonly dynamic?: boolean;
  readonly nullable?: boolean;
  readonly minimum?: number;
  readonly maximum?: number;
  /** Space-separated names for choice, callback and resource fields. */
  readonly choices?: string;
  /** JSON text used when the field is absent. */
  readonly fallback?: string;
  readonly help?: string;
  readonly fields?: readonly SceneField[];
  readonly minItems?: number;
  readonly maxItems?: number;
  /** Element fields: a change writes this node property instead of realizing. */
  readonly property?: number;
}

/** One validated argument, readable while its op runs. Absent values read as zero, false or empty. */
export interface SceneArg {
  readonly present: boolean;
  number(): number;
  integer(): bigint;
  bool(): boolean;
  text(): string;
  /** The index of a choice in its field's choices. */
  choice(): number;
  color(): Color;
  glyph(): string;
  member(name: string): SceneArg;
  /** Items of a list, or the positions of a tuple. */
  readonly items: number;
  item(index: number): SceneArg;
}

export interface SceneArgs {
  get(name: string): SceneArg;
}

/** Raw access to an element op's tree, for mounting any stock component. */
export interface SceneNativeScope {
  readonly arena: RawArena;
  /** A slot holding the scene's NtTree pointer. */
  readonly tree: number;
  /** Slots holding the parent NtNodeId, the mount options and the node realized before (zero at first). */
  readonly parent: number;
  readonly mount: number;
  readonly node: number;
  /** Report the element's node, given the address of an NtNodeId. */
  bind(node: number): void;
}

export interface SceneContext {
  readonly time: bigint;
  /** The element id, for element ops. */
  readonly element: string | undefined;
  /** True when the element was realized before. */
  readonly realized: boolean;
  /** Fail the op with a located message; the whole transaction rolls back. */
  fail(at: string | undefined, message: string): never;
  /** Run another command inside this transaction. */
  command(json: string | object): void;
  /** Element ops: mount the element's label, or update the one realized before. */
  label(text: Utf8, style?: Style): void;
  native<T>(call: (scope: SceneNativeScope) => T): T;
  /** Element ops: the scene time of the last command that changed the element's fields. */
  readonly authoredTime: bigint;
  /** The elements of the trial model in creation order. */
  elements(): readonly { readonly id: string; readonly op: string }[];
  /** An element's authored fields: every command for it merged, before expressions and fallbacks resolve. */
  authored(id: string): { readonly fields: unknown; readonly op: string };
  /** Collect: raise "/element/<id>/<what>" with a value and an optional JSON payload. */
  emit(what: string, value: number, payload?: unknown): void;
}

export interface SceneOp {
  readonly name: string;
  readonly help?: string;
  readonly kind?: "command" | "element" | "resource";
  readonly fields?: readonly SceneField[];
  /** Not allowed inside batch, trigger commands or schedule. */
  readonly topLevel?: boolean;
  /** Space-separated public C functions the op drives. */
  readonly realizes?: string;
  apply(context: SceneContext, args: SceneArgs): void;
  /** Cross-field validation after the field table. */
  check?(context: SceneContext, args: SceneArgs): void;
  /** After each dispatch and advance, turn component output into scene events with context.emit. */
  collect?(context: SceneContext, args: SceneArgs): void;
  /** Element ops: live state that input or time changed, as one JSON value, for snapshots. */
  save?(context: SceneContext): unknown;
  /** Put saved state back after a restore realized the element. */
  load?(context: SceneContext, state: unknown): void;
}

export type SceneCallback =
  | { readonly name: string; readonly help?: string; readonly kind: "paintHook"; readonly hook: PaintHook }
  | { readonly name: string; readonly help?: string; readonly kind: "digitsInk"; readonly ink: DigitsInk };

export interface SceneOptions {
  readonly stepsPerSecond?: number;
  readonly values?: number;
  readonly triggers?: number;
  readonly schedules?: number;
  readonly intents?: number;
  readonly elements?: number;
  readonly styleRules?: number;
  /** Commit an advance every N value steps; zero makes every advance one transaction. */
  readonly advanceChunkSteps?: number;
  readonly resources?: number;
  /** Register the stock vocabulary of every linked library; true when omitted. */
  readonly stock?: boolean;
}

export interface Scene {
  /** One command object or an array of them, as one transaction. */
  command(json: string | object): void;
  /** "where: why" for the last failure, or "" after a success. */
  readonly error: string;
  advance(nowUs: bigint, motion?: Motion): void;
  readonly time: bigint;
  /** Publish the scene's tree. The frame expires at the next scene call that changes it. */
  render(size: Size): Frame;
  /** Route a key, text, paste, pointer or wheel event, turn the intents it raised into scene events and run one value
   * tick. traverseFocus lets Tab and Shift+Tab move focus when nothing consumes them. */
  dispatch(at: bigint, input: SceneInput, policy?: SceneDispatchPolicy): { readonly consumed: boolean; readonly textDelivered: boolean };
  info(): unknown;
  help(): unknown;
  snapshot(): string;
  restore(snapshot: string): void;
  /** Read a component pack (docs/PACKS.md, nocturne.pack.v1) and keep it; the place op makes its components. */
  registerPack(pack: string | object): void;
  /** Forget a pack; what was placed from it stays. */
  unregisterPack(name: string): void;
  /** What a place request would run, without running it: commands, hidden parts, rules and target fields. */
  expand(request: string | object): unknown;
  /** The scene commands in the source of a program in C, Rust, Go, Python or TypeScript (chosen by the extension of
   * name), read without running it: the commands with their lines, live data, packs, a Studio project carried in
   * comments, and each part not read or given a value, by line. A refusal throws a SceneError saying why. */
  importSource(name: string, source: string | Uint8Array): unknown;
  registerOp(op: SceneOp): void;
  unregisterOp(name: string): void;
  registerCallback(callback: SceneCallback): void;
  unregisterCallback(name: string): void;
  /** Live data for this scene, described as data (<nocturne/scene_feed.h>): a JSON array whose entries name an
   * element, the option it writes and where the value comes from. Refuses an invalid list with INVALID_ARGUMENT. */
  createFeeds(list: string | object, options?: SceneFeedOptions): SceneFeeds;
  close(): void;
}

/** What the clock source shows at scene time zero: wallSeconds (Unix time) shifted by utcOffsetSeconds. Omitted,
 * midnight, 1 January 1970, plus the scene's time, the same on every machine. */
export interface SceneFeedOptions {
  readonly wallSeconds?: bigint | number;
  readonly utcOffsetSeconds?: number;
}

export interface SceneFeeds {
  /** The number of entries. */
  readonly length: number;
  /** Send what is due at nowUs, the scene's time. Every due source runs; the first refused write throws a
   * SceneError whose explanation names the element and field. */
  run(nowUs: bigint): void;
  /** "<id>.<field>: <the scene's reason>" for the last refused run, or "". */
  readonly error: string;
  close(): void;
}

export type SceneInput = HostEvent;

export interface SceneDispatchPolicy {
  readonly traverseFocus?: boolean;
}

export interface SceneRuntime {
  readonly raw: RawAPI;
  failure(code: number): Error;
  /** A native error carrying the scene's explanation. */
  sceneError(code: number, explanation: string): Error;
  callError(native: Error | null, failures: readonly CallbackFailure[]): Error;
  isolate<T>(call: () => T): T;
  paint(context: number, borrow: () => void, host: HookHost): Paint;
  /** The bridge trampoline for an op member: 0 apply, 1 check, 2 collect, 3 save, 4 load. */
  sceneTrampoline(kind: number): number;
  /** The size of the bridge's trampoline table. */
  readonly sceneOpSize: number;
}

const decoder = new TextDecoder();

/** A located refusal thrown by SceneContext.fail. */
class SceneFailure extends Error {
  constructor(readonly at: string | undefined, message: string) {
    super(message);
  }
}

function json(value: string | object): string {
  return typeof value === "string" ? value : JSON.stringify(value);
}

function constant(arena: RawArena, name: string): number {
  const value = arena.api.constant(name);
  if (value === undefined) throw arena.error(7);
  return Number(value);
}

/** Write a field table into lasting storage; strings and nested tables live as long as the registration. */
function fieldTable(arena: RawArena, fields: readonly SceneField[]): number {
  const type = "NtSceneField", size = arena.api.size(type);
  if (!fields.length) return 0;
  const base = arena.allocate(size * fields.length);
  fields.forEach((field, index) => {
    const at = base + index * size;
    const text = (name: string, value: string | undefined) => {
      if (value !== undefined) setNativeField(arena, at, type, name, arena.pointer(cString(arena, value)));
    };
    text("name", field.name);
    const kind = sceneFieldTypes.indexOf(field.type);
    if (kind < 0) throw arena.error(1);
    setNativeField(arena, at, type, "type", kind);
    const bounded = field.minimum !== undefined || field.maximum !== undefined;
    const flags = (field.required ? constant(arena, "NT_SCENE_REQUIRED") : 0)
      | (field.list ? constant(arena, "NT_SCENE_LIST") : 0) | (field.dynamic ? constant(arena, "NT_SCENE_DYNAMIC") : 0)
      | (field.nullable ? constant(arena, "NT_SCENE_NULLABLE") : 0) | (bounded ? constant(arena, "NT_SCENE_BOUNDED") : 0);
    setNativeField(arena, at, type, "flags", flags);
    arena.setFloat64(at + arena.api.field(type, "minimum").offset, field.minimum ?? -Number.MAX_VALUE);
    arena.setFloat64(at + arena.api.field(type, "maximum").offset, field.maximum ?? Number.MAX_VALUE);
    text("choices", field.choices);
    text("fallback", field.fallback);
    text("help", field.help);
    if (field.fields?.length) {
      setNativeField(arena, at, type, "fields", fieldTable(arena, field.fields));
      setNativeField(arena, at, type, "field_count", field.fields.length);
    }
    setNativeField(arena, at, type, "min_items", toU32(field.minItems ?? 0));
    setNativeField(arena, at, type, "max_items", toU32(field.maxItems ?? 0));
    setNativeField(arena, at, type, "property", toU32(field.property ?? 0));
  });
  return base;
}

/** Argument readers bound to one live callback frame. */
function sceneArgs(frame: RawCallbackFrame, args: number, live: () => void): SceneArgs {
  const arena = frame.arena;
  const wrap = (arg: number): SceneArg => {
    const read = (name: string) => {
      live();
      return arena.call(name, arg);
    };
    const unsigned = (name: string, result: string) => arena.unsigned(read(name), arena.api.size(result));
    return {
      get present() { return unsigned("nt_scene_present", "_Bool") !== 0n; },
      number: () => arena.float64(read("nt_scene_number")),
      integer: () => BigInt.asIntN(64, unsigned("nt_scene_integer", "int64_t")),
      bool: () => unsigned("nt_scene_bool", "_Bool") !== 0n,
      text: () => readByteView(arena, read("nt_scene_text")),
      choice: () => Number(unsigned("nt_scene_choice", "size_t")),
      color: () => readRGBA(arena, read("nt_scene_color")),
      glyph: () => {
        const glyph = read("nt_scene_glyph");
        return decoder.decode(arena.read(glyph + arena.api.field("NtGlyph", "utf8").offset,
          nativeField(arena, glyph, "NtGlyph", "length")));
      },
      member(name) {
        live();
        return wrap(arena.call("nt_scene_member", arg, cString(arena, name)));
      },
      get items() { return Number(unsigned("nt_scene_items", "size_t")); },
      item(index) {
        live();
        const slot = arena.value("size_t");
        arena.setUnsigned(slot, arena.api.size("size_t"), BigInt(toU32(index)));
        return wrap(arena.call("nt_scene_item", arg, slot));
      },
    };
  };
  return {
    get(name) {
      live();
      return wrap(arena.call("nt_scene_get", pointerSlot(arena, args), cString(arena, name)));
    },
  };
}

function labelOptions(arena: RawArena, text: Utf8, style?: Style): number {
  const type = "NtLabelOptions", options = arena.value(type);
  arena.write(options + arena.api.field(type, "text").offset, arena.read(arena.byteView(text), arena.api.size("NtByteView")));
  const label = options + arena.api.field(type, "style").offset;
  const width = label + arena.api.field("NtLabelStyle", "width").offset;
  setNativeField(arena, width, "NtWidthPolicy", "ambiguous", 1);
  setNativeField(arena, width, "NtWidthPolicy", "emoji", 2);
  setNativeField(arena, label, "NtLabelStyle", "tab_stop", 4);
  writeCellStyle(arena, label + arena.api.field("NtLabelStyle", "color").offset,
    style ?? { foreground: [235, 240, 250, 255], background: [0, 0, 0, 0] });
  return pointerSlot(arena, options);
}

function cText(arena: RawArena, address: number): string {
  if (!address) return "";
  let end = address;
  while (arena.read(end, 1)[0] !== 0) end++;
  return decoder.decode(arena.read(address, end - address));
}

class SceneFrame implements Frame {
  constructor(private readonly runtime: SceneRuntime, private readonly use: <T>(call: (arena: RawArena, frame: number) => T) => T) {}

  get size(): Size {
    return this.use((arena, frame) => nativeSize(arena, arena.call("nt_frame_size", pointerSlot(arena, frame))));
  }

  cell(at: Point): Cell {
    return this.use((arena, frame) => {
      const type = "NtCellView", out = arena.value(type), point = arena.value("NtCellPoint");
      setNativeField(arena, point, "NtCellPoint", "x", BigInt.asUintN(32, BigInt(at.x)));
      setNativeField(arena, point, "NtCellPoint", "y", BigInt.asUintN(32, BigInt(at.y)));
      arena.result("nt_frame_cell", pointerSlot(arena, frame), point, pointerSlot(arena, out));
      const { offset, size } = arena.api.field(type, "owner");
      return { owner: arena.unsigned(out + offset, size), glyph: readByteView(arena, out + arena.api.field(type, "glyph").offset),
        lead: nativeCellPoint(arena, out + arena.api.field(type, "lead").offset),
        columns: nativeField(arena, out, type, "glyph_columns"),
        style: readCellStyle(arena, out + arena.api.field(type, "style").offset) } satisfies Cell;
    });
  }
}

export function createScene(runtime: SceneRuntime, options: SceneOptions = {}): Scene {
  const raw = runtime.raw;
  let handle = 0, busy = false, publication = 0, frameAddress = 0;
  let failures: CallbackFailure[] = [];
  const ops = new Map<string, Registration>(), callbacks = new Map<string, Registration>();
  const host: HookHost = { raw, fail: (phase: HookPhase, cause: unknown) => failures.push({ phase, cause }),
    paint: (context, borrow) => runtime.paint(context, borrow, host), isolate: call => runtime.isolate(call) };

  raw.withArena(arena => {
    const type = "NtSceneOptions", native = arena.value(type);
    const set = (name: string, value: number | undefined) => setNativeField(arena, native, type, name, toU32(value ?? 0));
    set("steps_per_second", options.stepsPerSecond);
    set("values", options.values);
    set("triggers", options.triggers);
    set("schedules", options.schedules);
    set("intents", options.intents);
    set("elements", options.elements);
    set("style_rules", options.styleRules);
    set("advance_chunk_steps", options.advanceChunkSteps);
    set("resources", options.resources);
    const out = arena.value("pointer");
    arena.result("nt_scene_create", pointerSlot(arena, 0), pointerSlot(arena, native), pointerSlot(arena, out));
    handle = arena.pointer(out);
    if (options.stock === false) return;
    try {
      arena.result("nt_scene_register_stock", pointerSlot(arena, handle));
      for (const name of ["nt_scene_register_graph", "nt_scene_register_spatial", "nt_scene_register_simulation"]) {
        if (raw.signature(name)) arena.result(name, pointerSlot(arena, handle));
      }
    } catch (cause) {
      arena.call("nt_scene_destroy", pointerSlot(arena, handle));
      handle = 0;
      throw cause;
    }
  });

  /** Lend the scene to one synchronous call; host causes accompany a native refusal. */
  function use<T>(call: (arena: RawArena, scene: number) => T, changes = true, explain = false): T {
    if (!handle) throw runtime.failure(5);
    if (busy) throw runtime.failure(6);
    busy = true;
    if (changes) publication++;
    failures = [];
    try {
      return raw.withArena(arena => {
        try {
          return call(arena, pointerSlot(arena, handle));
        } catch (cause) {
          const code = (cause as { code?: number }).code;
          const error = explain && typeof code === "number" && code !== 0
            ? runtime.sceneError(code, decoder.decode(readError(arena))) : cause;
          if (failures.length) throw runtime.callError(error instanceof Error ? error : null, failures);
          throw error;
        }
      });
    } finally {
      failures = [];
      busy = false;
    }
  }

  function readError(arena: RawArena): Uint8Array {
    const text = arena.pointer(arena.call("nt_scene_error", pointerSlot(arena, handle)));
    if (!text) return new Uint8Array();
    let end = text;
    while (arena.read(end, 1)[0] !== 0) end++;
    return arena.read(text, end - text);
  }

  function writer<T>(name: string, read: (text: string) => T): T {
    return use((arena, scene) => {
      const out = arena.value("pointer");
      arena.result("nt_json_writer_create", pointerSlot(arena, 0), arena.value("size_t"), pointerSlot(arena, out));
      const writer = pointerSlot(arena, arena.pointer(out));
      try {
        arena.result(name, scene, writer);
        return read(readByteView(arena, arena.call("nt_json_writer_view", writer)));
      } finally {
        arena.call("nt_json_writer_destroy", writer);
      }
    }, name === "nt_scene_info" || name === "nt_scene_snapshot");
  }

  function contextFor(frame: RawCallbackFrame, context: number, live: () => void): SceneContext {
    const arena = frame.arena, slot = pointerSlot(arena, context);
    const node = () => {
      live();
      return arena.call("nt_scene_context_node", slot);
    };
    const nativeScope = (): SceneNativeScope => ({
      arena, tree: pointerSlot(arena, arena.pointer(arena.call("nt_scene_context_tree", slot))),
      parent: arena.call("nt_scene_context_parent", slot), mount: arena.call("nt_scene_context_mount", slot), node: node(),
      bind(address) {
        live();
        arena.result("nt_scene_context_bind", slot, address);
      },
    });
    return {
      get time() {
        live();
        return arena.unsigned(arena.call("nt_scene_context_time", slot), 8);
      },
      get element() {
        live();
        const text = arena.pointer(arena.call("nt_scene_context_element", slot));
        if (!text) return undefined;
        let end = text;
        while (arena.read(end, 1)[0] !== 0) end++;
        return decoder.decode(arena.read(text, end - text));
      },
      get realized() {
        return nativeField(arena, node(), "NtNodeId", "generation") !== 0;
      },
      fail(at, message) {
        throw new SceneFailure(at, message);
      },
      command(value) {
        live();
        arena.result("nt_scene_context_command", slot, arena.byteView(json(value)));
      },
      label(text, style) {
        live();
        const scope = nativeScope();
        const options = labelOptions(arena, text, style);
        if (nativeField(arena, scope.node, "NtNodeId", "generation") !== 0) {
          arena.result("nt_label_set", scope.tree, scope.node, options);
          return;
        }
        const out = arena.value("NtNodeId");
        arena.result("nt_label_mount", scope.tree, scope.parent, scope.mount, options, pointerSlot(arena, out));
        scope.bind(out);
      },
      native(call) {
        live();
        return call(nativeScope());
      },
      get authoredTime() {
        live();
        return arena.unsigned(arena.call("nt_scene_context_authored_time", slot), 8);
      },
      elements() {
        live();
        const count = Number(arena.unsigned(arena.call("nt_scene_context_element_count", slot), arena.api.size("size_t")));
        return Array.from({ length: count }, (_, index) => {
          const at = arena.value("size_t"), op = arena.value("pointer");
          arena.setUnsigned(at, arena.api.size("size_t"), BigInt(index));
          const id = cText(arena, arena.pointer(arena.call("nt_scene_context_element_at", slot, at, pointerSlot(arena, op))));
          return { id, op: cText(arena, arena.pointer(op)) };
        });
      },
      authored(id) {
        live();
        const document = arena.value("pointer"), op = arena.value("pointer");
        arena.result("nt_scene_context_authored", slot, cString(arena, id), pointerSlot(arena, document), pointerSlot(arena, op));
        const token = arena.value("uint32_t");
        const span = arena.call("nt_json_span", pointerSlot(arena, arena.pointer(document)), token);
        return { fields: JSON.parse(readByteView(arena, span)), op: cText(arena, arena.pointer(op)) };
      },
      emit(what, value, payload) {
        live();
        const number = arena.value("double");
        arena.setFloat64(number, value);
        arena.result("nt_scene_context_emit", slot, cString(arena, what), number,
          arena.byteView(payload === undefined ? "" : JSON.stringify(payload)));
      },
    };
  }

  /** One host callback of an op; refusals become located scene errors. */
  function opHandler(name: "NtSceneApply" | "NtSceneSave" | "NtSceneLoad",
    run: (frame: RawCallbackFrame, context: number, live: () => void) => void): RawCallbacks {
    return raw.callbacks({
      [name](frame: RawCallbackFrame) {
        let active = true;
        const live = () => { if (!active) throw runtime.failure(5); };
        const arena = frame.arena, context = arena.pointer(frame.argument(0));
        const refuse = (at: string | undefined, message: string) => {
          const status = arena.call("nt_scene_context_fail", pointerSlot(arena, context),
            at === undefined ? pointerSlot(arena, 0) : cString(arena, at), cString(arena, message));
          return frame.returnValue(status);
        };
        try {
          const result: unknown = runtime.isolate(() => run(frame, context, live));
          if (result instanceof Promise) throw new TypeError("Scene ops must return synchronously");
          return undefined;
        } catch (cause) {
          if (cause instanceof SceneFailure) return refuse(cause.at, cause.message);
          const code = (cause as { code?: number }).code;
          if (typeof code === "number" && code > 0 && code < 9) {
            const status = arena.value("NtResult");
            arena.setUnsigned(status, arena.api.size("NtResult"), BigInt(code));
            return frame.returnValue(status);
          }
          failures.push({ phase: "sceneOp", cause });
          return refuse(undefined, cause instanceof Error ? cause.message : String(cause));
        } finally {
          active = false;
        }
      },
    });
  }

  /** Register an op's callbacks and fill the trampoline table every member forwards through. */
  function opCallbacks(op: SceneOp, lasting: RawArena, record: number): Registration {
    const made: RawCallbacks[] = [];
    try {
      const args = (member: "apply" | "check" | "collect") => {
        const call = op[member];
        if (!call) return undefined;
        const handler = opHandler("NtSceneApply", (frame, context, live) =>
          call.call(op, contextFor(frame, context, live), sceneArgs(frame, frame.arena.pointer(frame.argument(1)), live)));
        made.push(handler);
        return handler;
      };
      const apply = args("apply")!, check = args("check"), collect = args("collect");
      const save = op.save ? opHandler("NtSceneSave", (frame, context, live) => {
        const value = op.save!.call(op, contextFor(frame, context, live));
        if (value === undefined) return;
        frame.arena.result("nt_json_write_raw", pointerSlot(frame.arena, frame.arena.pointer(frame.argument(1))),
          frame.arena.byteView(JSON.stringify(value)));
      }) : undefined;
      if (save) made.push(save);
      const load = op.load ? opHandler("NtSceneLoad", (frame, context, live) => {
        const local = frame.arena, document = local.pointer(frame.argument(1));
        const token = local.unsigned(frame.argument(2), 4);
        const span = local.call("nt_json_span", pointerSlot(local, document), (() => {
          const slot = local.value("uint32_t");
          local.setUnsigned(slot, 4, token);
          return slot;
        })());
        op.load!.call(op, contextFor(frame, context, live), JSON.parse(readByteView(local, span)));
      }) : undefined;
      if (load) made.push(load);
      const table = lasting.allocate(runtime.sceneOpSize);
      const word = (index: number, value: number) => lasting.setUnsigned(table + index * 4, 4, BigInt(value));
      word(0, apply.function("NtSceneApply"));
      if (save) word(1, save.function("NtSceneSave"));
      if (load) word(2, load.function("NtSceneLoad"));
      [apply, check, collect, save, load].forEach((handler, index) => word(3 + index, handler?.context ?? 0));
      const type = "NtSceneOp";
      setNativeField(lasting, record, type, "apply", runtime.sceneTrampoline(0));
      if (check) setNativeField(lasting, record, type, "check", runtime.sceneTrampoline(1));
      if (collect) setNativeField(lasting, record, type, "collect", runtime.sceneTrampoline(2));
      if (save) setNativeField(lasting, record, type, "save", runtime.sceneTrampoline(3));
      if (load) setNativeField(lasting, record, type, "load", runtime.sceneTrampoline(4));
      setNativeField(lasting, record, type, "user", table);
      return new Registration(undefined, undefined, made.map(handler => new Registration(handler)));
    } catch (cause) {
      for (const handler of made) handler.close();
      throw cause;
    }
  }

  function release(map: Map<string, Registration>, name: string): void {
    map.get(name)?.close();
    map.delete(name);
  }

  return {
    command(value) {
      use((arena, scene) => arena.result("nt_scene_command", scene, arena.byteView(json(value))), true, true);
    },
    createFeeds(list, feedOptions = {}) {
      if (!handle) throw runtime.failure(5);
      let feeds = raw.withArena(arena => {
        const type = "NtSceneFeedOptions", native = arena.value(type);
        setNativeField(arena, native, type, "wall_seconds", BigInt.asUintN(64, BigInt(feedOptions.wallSeconds ?? 0)));
        setNativeField(arena, native, type, "utc_offset_seconds", (feedOptions.utcOffsetSeconds ?? 0) >>> 0);
        const out = arena.value("pointer");
        arena.result("nt_scene_feeds_create", pointerSlot(arena, 0), arena.byteView(json(list)), pointerSlot(arena, native),
          pointerSlot(arena, out));
        return arena.pointer(out);
      });
      const live = () => {
        if (!feeds) throw runtime.failure(5);
        return feeds;
      };
      const errorText = () => raw.withArena(arena => cText(arena, arena.pointer(arena.call("nt_scene_feeds_error",
        pointerSlot(arena, live())))));
      return {
        get length() {
          return raw.withArena(arena => Number(arena.unsigned(arena.call("nt_scene_feeds_count", pointerSlot(arena, live())),
            arena.api.size("size_t"))));
        },
        run(nowUs) {
          const at = live();
          try {
            use((arena, scene) => {
              const now = arena.value("NtTimeUs");
              arena.setUnsigned(now, 8, toU64(nowUs));
              arena.result("nt_scene_feeds_run", pointerSlot(arena, at), scene, now);
            });
          } catch (cause) {
            const code = (cause as { code?: number }).code;
            if (typeof code === "number" && code !== 0) throw runtime.sceneError(code, errorText());
            throw cause;
          }
        },
        get error() {
          return errorText();
        },
        close() {
          if (feeds) {
            const at = feeds;
            feeds = 0;
            raw.withArena(arena => arena.call("nt_scene_feeds_destroy", pointerSlot(arena, at)));
          }
        },
      };
    },
    get error() {
      if (!handle) throw runtime.failure(5);
      return raw.withArena(arena => decoder.decode(readError(arena)));
    },
    advance(nowUs, motion = "full") {
      if (motion !== "full" && motion !== "reduced") throw runtime.failure(1);
      use((arena, scene) => {
        const policy = arena.value("NtMotionPolicy");
        arena.setUnsigned(policy, arena.api.size("NtMotionPolicy"), motion === "reduced" ? 1n : 0n);
        const at = arena.value("NtTimeUs");
        arena.setUnsigned(at, 8, toU64(nowUs));
        arena.result("nt_scene_advance", scene, at, policy);
      }, true, true);
    },
    get time() {
      return use((arena, scene) => arena.unsigned(arena.call("nt_scene_time", scene), 8), false);
    },
    render(size) {
      return use((arena, scene) => {
        const cells = arena.value("NtCellSize"), out = arena.value("pointer");
        writeNativeSize(arena, cells, size);
        try {
          arena.result("nt_scene_render", scene, cells, pointerSlot(arena, out));
        } catch (cause) {
          frameAddress = 0;
          throw cause;
        }
        frameAddress = arena.pointer(out);
        const issued = publication;
        return new SceneFrame(runtime, call => {
          if (!handle || issued !== publication) throw runtime.failure(5);
          if (busy) throw runtime.failure(6);
          return raw.withArena(local => call(local, frameAddress));
        });
      });
    },
    dispatch(at, input, policy) {
      return use((arena, scene) => {
        const event = arena.value("NtEvent");
        const text = writeEvent(arena, event, at, input);
        const out = arena.value("NtDispatchResult");
        let native = 0;
        if (policy?.traverseFocus) {
          native = arena.value("NtDispatchPolicy");
          setNativeField(arena, native, "NtDispatchPolicy", "traverse_focus", 1);
        }
        arena.result("nt_scene_dispatch", scene, pointerSlot(arena, event), arena.byteView(text), pointerSlot(arena, native),
          pointerSlot(arena, out));
        return { consumed: nativeField(arena, out, "NtDispatchResult", "consumed") !== 0,
          textDelivered: nativeField(arena, out, "NtDispatchResult", "text_delivered") !== 0 };
      }, true, true);
    },
    info: () => writer("nt_scene_info", text => JSON.parse(text)),
    help: () => writer("nt_scene_help", text => JSON.parse(text)),
    snapshot: () => writer("nt_scene_snapshot", text => text),
    restore(snapshot) {
      use((arena, scene) => arena.result("nt_scene_restore", scene, arena.byteView(snapshot)), true, true);
    },
    registerPack(pack) {
      use((arena, scene) => arena.result("nt_scene_register_pack", scene, arena.byteView(json(pack))), false, true);
    },
    unregisterPack(name) {
      use((arena, scene) => arena.result("nt_scene_unregister_pack", scene, cString(arena, name)), false);
    },
    expand(request) {
      return use((arena, scene) => {
        const out = arena.value("pointer");
        arena.result("nt_json_writer_create", pointerSlot(arena, 0), arena.value("size_t"), pointerSlot(arena, out));
        const writer = pointerSlot(arena, arena.pointer(out));
        try {
          arena.result("nt_scene_expand", scene, arena.byteView(json(request)), writer);
          return JSON.parse(readByteView(arena, arena.call("nt_json_writer_view", writer)));
        } finally {
          arena.call("nt_json_writer_destroy", writer);
        }
      }, false, true);
    },
    importSource(name, source) {
      return use((arena, scene) => {
        const out = arena.value("pointer");
        arena.result("nt_json_writer_create", pointerSlot(arena, 0), arena.value("size_t"), pointerSlot(arena, out));
        const writer = pointerSlot(arena, arena.pointer(out));
        try {
          arena.result("nt_scene_import", scene, cString(arena, name), arena.byteView(source), writer);
          return JSON.parse(readByteView(arena, arena.call("nt_json_writer_view", writer)));
        } finally {
          arena.call("nt_json_writer_destroy", writer);
        }
      }, false, true);
    },
    registerOp(op) {
      if (typeof op?.apply !== "function" || typeof op.name !== "string") throw runtime.failure(1);
      const lasting = raw.openArena();
      let handlers: Registration | undefined;
      try {
        const record = lasting.value("NtSceneOp");
        handlers = opCallbacks(op, lasting, record);
        use(arena => {
          const type = "NtSceneOp";
          setNativeField(lasting, record, type, "name", lasting.pointer(cString(lasting, op.name)));
          if (op.help !== undefined) setNativeField(lasting, record, type, "help", lasting.pointer(cString(lasting, op.help)));
          const kind = ["command", "element", "resource"].indexOf(op.kind ?? "command");
          if (kind < 0) throw runtime.failure(1);
          setNativeField(lasting, record, type, "kind", kind);
          const fields = op.fields ?? [];
          setNativeField(lasting, record, type, "fields", fieldTable(lasting, fields));
          setNativeField(lasting, record, type, "field_count", fields.length);
          setNativeField(lasting, record, type, "flags", op.topLevel ? constant(arena, "NT_SCENE_OP_TOP_LEVEL") : 0);
          if (op.realizes !== undefined) setNativeField(lasting, record, type, "realizes", lasting.pointer(cString(lasting, op.realizes)));
          arena.result("nt_scene_register", pointerSlot(arena, handle), pointerSlot(arena, record));
        }, false);
      } catch (cause) {
        handlers?.close();
        lasting.close();
        throw cause;
      }
      release(ops, op.name);
      ops.set(op.name, new Registration(undefined, undefined, [handlers], lasting));
    },
    unregisterOp(name) {
      use(arena => arena.result("nt_scene_unregister", pointerSlot(arena, handle), cString(arena, name)), false);
      release(ops, name);
    },
    registerCallback(callback) {
      const lasting = raw.openArena();
      let registration: Registration | undefined;
      try {
        use(arena => {
          const type = "NtSceneCallback", record = arena.value(type);
          setNativeField(arena, record, type, "name", arena.pointer(cString(arena, callback.name)));
          if (callback.help !== undefined) setNativeField(arena, record, type, "help", lasting.pointer(cString(lasting, callback.help)));
          if (callback.kind === "paintHook") {
            setNativeField(arena, record, type, "kind", constant(arena, "NT_SCENE_CALLBACK_PAINT_HOOK"));
            registration = paintHookRecord(host, arena, record + arena.api.field(type, "paint").offset, callback.hook);
          } else if (callback.kind === "digitsInk") {
            setNativeField(arena, record, type, "kind", constant(arena, "NT_SCENE_CALLBACK_DIGITS_INK"));
            registration = digitsInkRecord(host, arena, record + arena.api.field(type, "ink").offset, callback.ink);
          } else {
            throw runtime.failure(1);
          }
          arena.result("nt_scene_register_callback", pointerSlot(arena, handle), pointerSlot(arena, record));
        }, false);
      } catch (cause) {
        registration?.close();
        lasting.close();
        throw cause;
      }
      release(callbacks, callback.name);
      callbacks.set(callback.name, new Registration(undefined, undefined, registration ? [registration] : [], lasting));
    },
    unregisterCallback(name) {
      use(arena => arena.result("nt_scene_unregister_callback", pointerSlot(arena, handle), cString(arena, name)), false);
      release(callbacks, name);
    },
    close() {
      if (!handle || busy) {
        if (busy) throw runtime.failure(6);
        return;
      }
      raw.withArena(arena => arena.call("nt_scene_destroy", pointerSlot(arena, handle)));
      handle = 0;
      for (const map of [ops, callbacks]) {
        for (const registration of map.values()) registration.close();
        map.clear();
      }
    },
  };
}

