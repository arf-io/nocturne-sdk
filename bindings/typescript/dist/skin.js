import { setNativeField, nativeField, toI32, toU64 } from "./native.js";
export const glyphRampKinds = ["solid", "eighthsRight", "eighthsUp", "brailleRight", "brailleUp", "shade",
    "squares", "line", "ascii"];
export const borderStyles = ["square", "rounded", "double", "heavy", "ascii"];
const borderFields = { horizontal: "horizontal", vertical: "vertical", topLeft: "top_left", topRight: "top_right",
    bottomLeft: "bottom_left", bottomRight: "bottom_right" };
const markFields = { buttonOpen: "button_open", buttonClose: "button_close", itemOff: "item_off", itemOn: "item_on",
    checkboxOff: "checkbox_off", checkboxOn: "checkbox_on", radioOff: "radio_off", radioOn: "radio_on",
    listOff: "list_off", listOn: "list_on", choiceDisabled: "choice_disabled", selectClosed: "select_closed",
    selectOpen: "select_open" };
const rampConstants = { solid: "NT_RAMP_SOLID", eighthsRight: "NT_RAMP_EIGHTHS_RIGHT",
    eighthsUp: "NT_RAMP_EIGHTHS_UP", brailleRight: "NT_RAMP_BRAILLE_RIGHT", brailleUp: "NT_RAMP_BRAILLE_UP",
    shade: "NT_RAMP_SHADE", squares: "NT_RAMP_SQUARES", line: "NT_RAMP_LINE", ascii: "NT_RAMP_ASCII" };
const borderConstants = { square: "NT_BORDER_SQUARE", rounded: "NT_BORDER_ROUNDED",
    double: "NT_BORDER_DOUBLE", heavy: "NT_BORDER_HEAVY", ascii: "NT_BORDER_ASCII" };
const decoder = new TextDecoder();
function constantSlot(arena, type, name) {
    const value = arena.api.constant(name);
    if (value === undefined)
        throw arena.error(7);
    const slot = arena.value(type);
    arena.setUnsigned(slot, arena.api.size(type), value);
    return slot;
}
/** Inline UTF-8 (NtGlyph or NtMark) at address. */
function readInline(arena, address, type) {
    const length = nativeField(arena, address, type, "length");
    return decoder.decode(arena.read(address + arena.api.field(type, "utf8").offset, length));
}
function writeInline(arena, address, type, text) {
    if (typeof text !== "string")
        throw arena.error(1);
    const made = type === "NtGlyph" ? arena.call("nt_glyph_utf8", arena.byteView(text))
        : arena.call("nt_mark_text", cString(arena, text));
    if (text.length && !nativeField(arena, made, type, "length"))
        throw arena.error(1);
    arena.write(address, arena.read(made, arena.api.size(type)));
}
export function cString(arena, text) {
    const bytes = new TextEncoder().encode(text);
    if (bytes.includes(0))
        throw new RangeError("C strings cannot contain NUL");
    const data = arena.allocate(bytes.length + 1);
    arena.write(data, bytes);
    const slot = arena.value("pointer");
    arena.setPointer(slot, data);
    return slot;
}
export function writeGlyph(arena, address, glyph) {
    if (glyph !== undefined && glyph !== "")
        writeInline(arena, address, "NtGlyph", glyph);
}
export function readGlyph(arena, address) {
    return readInline(arena, address, "NtGlyph");
}
/** A validated glyph; throws INVALID_ARGUMENT for anything nt_glyph_utf8 refuses. */
export function glyph(arena, text) {
    const out = arena.value("NtGlyph");
    writeInline(arena, out, "NtGlyph", text);
    return readGlyph(arena, out);
}
export function writeRamp(arena, address, ramp) {
    if (ramp === undefined)
        return;
    const type = "NtGlyphRamp";
    if (typeof ramp === "string") {
        if (!Object.hasOwn(rampConstants, ramp))
            throw arena.error(1);
        const made = arena.call("nt_glyph_ramp", constantSlot(arena, "NtGlyphRampKind", rampConstants[ramp]));
        arena.write(address, arena.read(made, arena.api.size(type)));
        return;
    }
    const limit = Number(arena.api.constant("NT_GLYPH_RAMP_STEPS"));
    if (!Array.isArray(ramp) || ramp.length > limit)
        throw arena.error(1);
    const steps = address + arena.api.field(type, "steps").offset, size = arena.api.size("NtGlyph");
    ramp.forEach((step, index) => writeInline(arena, steps + index * size, "NtGlyph", step));
    setNativeField(arena, address, type, "count", ramp.length);
}
export function readRamp(arena, address) {
    const type = "NtGlyphRamp", count = nativeField(arena, address, type, "count");
    const steps = address + arena.api.field(type, "steps").offset, size = arena.api.size("NtGlyph");
    return Array.from({ length: count }, (_, index) => readGlyph(arena, steps + index * size));
}
export function glyphRamp(arena, kind) {
    const out = arena.value("NtGlyphRamp");
    writeRamp(arena, out, kind);
    return readRamp(arena, out);
}
export function writePattern(arena, address, pattern) {
    if (pattern === undefined)
        return;
    const type = "NtGlyphPattern";
    const glyphs = typeof pattern.glyphs === "string" ? [...pattern.glyphs] : pattern.glyphs;
    const limit = Number(arena.api.constant("NT_GLYPH_PATTERN_STEPS"));
    if (!Array.isArray(glyphs) || glyphs.length > limit)
        throw arena.error(1);
    const cells = address + arena.api.field(type, "glyphs").offset, size = arena.api.size("NtGlyph");
    glyphs.forEach((step, index) => writeInline(arena, cells + index * size, "NtGlyph", step));
    setNativeField(arena, address, type, "count", glyphs.length);
    setNativeField(arena, address, type, "offset", BigInt.asUintN(32, BigInt(toI32(pattern.offset ?? 0))));
    setNativeField(arena, address, type, "step_us", toU64(pattern.stepUs ?? 0n));
    setNativeField(arena, address, type, "backward", pattern.backward ? 1 : 0);
}
export function readPattern(arena, address) {
    const type = "NtGlyphPattern", count = nativeField(arena, address, type, "count");
    const cells = address + arena.api.field(type, "glyphs").offset, size = arena.api.size("NtGlyph");
    const { offset, size: wide } = arena.api.field(type, "step_us");
    return { glyphs: Array.from({ length: count }, (_, index) => readGlyph(arena, cells + index * size)),
        offset: nativeField(arena, address, type, "offset", true), stepUs: arena.unsigned(address + offset, wide),
        backward: nativeField(arena, address, type, "backward") !== 0 };
}
/** The C pattern constructor: one glyph per scalar of text. */
export function glyphPattern(arena, text, stepUs) {
    const step = arena.value("NtTimeUs");
    arena.setUnsigned(step, 8, toU64(stepUs));
    const made = arena.call("nt_glyph_pattern", cString(arena, text), step);
    if (text.length && !nativeField(arena, made, "NtGlyphPattern", "count"))
        throw arena.error(1);
    return readPattern(arena, made);
}
export function writeBorder(arena, address, border) {
    if (border === undefined)
        return;
    const type = "NtBorderGlyphs";
    if (typeof border === "string") {
        if (!Object.hasOwn(borderConstants, border))
            throw arena.error(1);
        const made = arena.call("nt_border_glyphs", constantSlot(arena, "NtBorderStyle", borderConstants[border]));
        arena.write(address, arena.read(made, arena.api.size(type)));
        return;
    }
    for (const [key, field] of Object.entries(borderFields)) {
        writeGlyph(arena, address + arena.api.field(type, field).offset, border[key]);
    }
}
export function borderGlyphs(arena, style) {
    const type = "NtBorderGlyphs", out = arena.value(type);
    writeBorder(arena, out, style);
    return Object.fromEntries(Object.entries(borderFields).map(([key, field]) => [key, readGlyph(arena, out + arena.api.field(type, field).offset)]));
}
/** Marks start from the stock ASCII set; a given key replaces one mark and "" draws none. */
export function writeMarks(arena, address, marks) {
    const type = "NtControlMarks";
    arena.write(address, arena.read(arena.call("nt_control_marks_default"), arena.api.size(type)));
    for (const [key, field] of Object.entries(markFields)) {
        const text = marks[key];
        if (text === undefined)
            continue;
        const target = address + arena.api.field(type, field).offset;
        if (text === "")
            arena.write(target, new Uint8Array(arena.api.size("NtMark")));
        else
            writeInline(arena, target, "NtMark", text);
    }
}
export function defaultControlMarks(arena) {
    const type = "NtControlMarks", out = arena.call("nt_control_marks_default");
    return Object.fromEntries(Object.entries(markFields).map(([key, field]) => [key, readInline(arena, out + arena.api.field(type, field).offset, "NtMark")]));
}
