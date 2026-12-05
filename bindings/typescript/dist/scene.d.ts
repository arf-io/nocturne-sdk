import type { CallbackFailure, Color, Frame, Motion, Paint, Size, Style, Utf8 } from "./index.js";
import type { RawAPI, RawArena } from "./raw.js";
import { type DigitsInk } from "./charts.js";
import { type HookHost, type PaintHook } from "./hooks.js";
import { type HostEvent } from "./native.js";
export declare const sceneFieldTypes: readonly ["number", "integer", "boolean", "string", "choice", "color", "glyph", "element", "path", "json", "object", "expression", "condition", "command", "callback", "map", "tuple", "resource"];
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
    elements(): readonly {
        readonly id: string;
        readonly op: string;
    }[];
    /** An element's authored fields: every command for it merged, before expressions and fallbacks resolve. */
    authored(id: string): {
        readonly fields: unknown;
        readonly op: string;
    };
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
export type SceneCallback = {
    readonly name: string;
    readonly help?: string;
    readonly kind: "paintHook";
    readonly hook: PaintHook;
} | {
    readonly name: string;
    readonly help?: string;
    readonly kind: "digitsInk";
    readonly ink: DigitsInk;
};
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
    dispatch(at: bigint, input: SceneInput, policy?: SceneDispatchPolicy): {
        readonly consumed: boolean;
        readonly textDelivered: boolean;
    };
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
export declare function createScene(runtime: SceneRuntime, options?: SceneOptions): Scene;
