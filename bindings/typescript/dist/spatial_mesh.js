import { averageCode } from "./charts.js";
import { cameraPointer, checkedCount, field, pointer, readDouble, readUInt, readVector, transformPointer, writeProjection, writeUInt, writeVector } from "./spatial.js";
function uint32(value) {
    if (!Number.isInteger(value) || value < 0 || value > 0xffffffff)
        throw new RangeError("Expected an unsigned 32-bit integer");
    return BigInt(value);
}
function uint64(value) {
    if (typeof value !== "bigint" || BigInt.asUintN(64, value) !== value)
        throw new RangeError("Expected an unsigned 64-bit bigint");
    return value;
}
function writeSize(arena, address, size) {
    writeUInt(arena, address, "NtCellSize", "columns", uint32(size.columns));
    writeUInt(arena, address, "NtCellSize", "rows", uint32(size.rows));
}
function readSize(arena, address) {
    return { columns: Number(readUInt(arena, address, "NtCellSize", "columns")),
        rows: Number(readUInt(arena, address, "NtCellSize", "rows")) };
}
function writeUV(arena, address, uv) {
    arena.setFloat64(field(arena, address, "NtPoint", "x"), uv.x);
    arena.setFloat64(field(arena, address, "NtPoint", "y"), uv.y);
}
function readUV(arena, address) {
    return { x: readDouble(arena, address, "NtPoint", "x"), y: readDouble(arena, address, "NtPoint", "y") };
}
function cellSlot(arena, point) {
    const type = "NtCellPoint", address = arena.value(type);
    for (const axis of ["x", "y"]) {
        const value = point[axis];
        if (!Number.isInteger(value) || value < -0x80000000 || value > 0x7fffffff) {
            throw new RangeError("Expected a signed 32-bit integer");
        }
        writeUInt(arena, address, type, axis, BigInt(value));
    }
    return address;
}
function readCellPoint(arena, address) {
    const coordinate = (axis) => Number(BigInt.asIntN(32, readUInt(arena, address, "NtCellPoint", axis)));
    return { x: coordinate("x"), y: coordinate("y") };
}
function writeColor(arena, address, color) {
    const rgba = new Uint8Array(4);
    for (let i = 0; i < rgba.length; i++) {
        const channel = color[i];
        if (!Number.isInteger(channel) || channel < 0 || channel > 255)
            throw new RangeError("Expected a color channel from zero to 255");
        rgba[i] = channel;
    }
    arena.write(address, rgba);
}
function readColor(arena, address) {
    const data = arena.read(address, arena.api.size("NtRgba"));
    return [data[0], data[1], data[2], data[3]];
}
function sizeSlot(arena, value) {
    const out = arena.value("size_t");
    arena.setUnsigned(out, arena.api.size("size_t"), uint32(value));
    return out;
}
function samplingSlot(arena, mode, failure) {
    const code = ["cell", "halfBlock", "braille", "hybrid"].indexOf(mode);
    if (code < 0)
        throw failure(1);
    const out = arena.value("NtSamplingMode");
    arena.setUnsigned(out, arena.api.size("NtSamplingMode"), BigInt(code));
    return out;
}
/** A native object closed by its handle, and kept alive while a mount borrows it. */
function nativeOwner(raw, address, destroy, failure) {
    let closed = false, borrowers = 0;
    const release = () => {
        if (!address || !closed || borrowers)
            return;
        const native = address;
        address = 0;
        raw.withArena(arena => arena.call(destroy, pointer(arena, native)));
    };
    return {
        active() {
            if (!address || closed)
                throw failure(5);
            return address;
        },
        close() {
            closed = true;
            release();
        },
        retain() {
            if (!address || closed)
                throw failure(5);
            borrowers++;
            let held = true;
            return () => {
                if (!held)
                    return;
                held = false;
                borrowers--;
                release();
            };
        },
    };
}
const dataType = "NtSpatialMeshData";
const vertexType = "NtSpatialVertex";
const faceType = "NtSpatialFace";
function meshInput(arena, data, failure) {
    const out = arena.value(dataType);
    const { vertices, faces } = data;
    const vStride = arena.api.size(vertexType), fStride = arena.api.size(faceType);
    const vCount = checkedCount(vertices.length, vStride, failure), fCount = checkedCount(faces.length, fStride, failure);
    const vBase = vCount ? arena.allocate(vCount * vStride) : 0;
    const fBase = fCount ? arena.allocate(fCount * fStride) : 0;
    for (let i = 0; i < vCount; i++) {
        const address = vBase + i * vStride;
        const { position, uv } = vertices[i];
        writeVector(arena, field(arena, address, vertexType, "position"), position);
        writeUV(arena, field(arena, address, vertexType, "uv"), uv);
    }
    const indexSize = arena.api.size("uint32_t");
    for (let i = 0; i < fCount; i++) {
        const address = fBase + i * fStride;
        const { indices, primitiveId } = faces[i];
        if (indices.length !== 3)
            throw failure(1);
        const start = field(arena, address, faceType, "indices");
        for (let j = 0; j < 3; j++)
            arena.setUnsigned(start + j * indexSize, indexSize, uint32(indices[j]));
        writeUInt(arena, address, faceType, "primitive_id", uint64(primitiveId));
    }
    arena.setPointer(field(arena, out, dataType, "vertices"), vBase);
    arena.setPointer(field(arena, out, dataType, "faces"), fBase);
    writeUInt(arena, out, dataType, "vertex_count", BigInt(vCount));
    writeUInt(arena, out, dataType, "face_count", BigInt(fCount));
    for (const [key, name, count] of [["vertexColors", "vertex_colors", vCount], ["faceColors", "face_colors", fCount]]) {
        const colors = data[key];
        if (colors === undefined)
            continue;
        if (colors.length !== count)
            throw failure(1);
        arena.setPointer(field(arena, out, dataType, name), colorArray(arena, colors, failure));
    }
    return pointer(arena, out);
}
function colorArray(arena, colors, failure) {
    const size = arena.api.size("NtRgba"), count = checkedCount(colors.length, size, failure);
    const base = count ? arena.allocate(count * size) : 0;
    for (let i = 0; i < count; i++)
        writeColor(arena, base + i * size, colors[i]);
    return base;
}
function vectorArray(arena, points, failure) {
    const size = arena.api.size("NtVec3"), count = checkedCount(points.length, size, failure);
    const base = count ? arena.allocate(count * size) : 0;
    for (let i = 0; i < count; i++)
        writeVector(arena, base + i * size, points[i]);
    return base;
}
/** Write NtSpatialLines or NtSpatialPoints records into arena; returns the array address. */
export function geometryArray(arena, kind, items, failure) {
    const type = kind === "lines" ? "NtSpatialLines" : "NtSpatialPoints";
    const size = arena.api.size(type), count = checkedCount(items.length, size, failure);
    const base = count ? arena.allocate(count * size) : 0;
    for (let i = 0; i < count; i++) {
        const at = base + i * size, item = items[i];
        arena.setPointer(field(arena, at, type, "points"), vectorArray(arena, item.points, failure));
        writeUInt(arena, at, type, "count", BigInt(item.points.length));
        if (item.colors) {
            if (item.colors.length !== item.points.length)
                throw failure(1);
            arena.setPointer(field(arena, at, type, "colors"), colorArray(arena, item.colors, failure));
        }
        writeColor(arena, field(arena, at, type, "color"), item.color ?? [255, 255, 255, 255]);
        arena.setFloat64(field(arena, at, type, "depth_bias"), item.depthBias ?? 0);
        if (item.transform)
            arena.setPointer(field(arena, at, type, "transform"), arena.pointer(transformPointer(arena, item.transform, failure)));
        writeUInt(arena, at, type, "object_id", uint64(item.objectId ?? 0n));
        writeUInt(arena, at, type, "owner", uint64(item.owner ?? 0n));
        if (kind === "lines") {
            writeUInt(arena, at, type, "strip", item.strip ? 1n : 0n);
        }
        else {
            arena.setFloat64(field(arena, at, type, "radius"), item.radius ?? 0);
            arena.setFloat64(field(arena, at, type, "world_radius"), item.worldRadius ?? 0);
        }
    }
    return base;
}
export function writeLight(arena, address, light) {
    const type = "NtSpatialLight";
    writeVector(arena, field(arena, address, type, "direction"), light.direction);
    arena.setFloat64(field(arena, address, type, "ambient"), light.ambient ?? 0);
    writeUInt(arena, address, type, "view_space", light.viewSpace ? 1n : 0n);
}
export function writeSampleOptions(arena, address, sampling, failure) {
    const value = typeof sampling === "string" ? { mode: sampling } : sampling;
    const mode = ["cell", "halfBlock", "braille", "hybrid"].indexOf(value.mode);
    if (mode < 0)
        throw failure(1);
    writeUInt(arena, address, "NtSampleOptions", "mode", BigInt(mode));
    writeUInt(arena, address, "NtSampleOptions", "average", BigInt(averageCode(arena, value.average)));
}
const fragmentKinds = ["triangle", "line", "point"];
/** Register a fragment shade; failures are collected for the caller. */
export function spatialShade(raw, shade, report, name = "NtSpatialRasterOptions.shade") {
    return raw.callbacks({
        [name]: frame => {
            const arena = frame.arena, at = arena.pointer(frame.argument(0)), type = "NtSpatialFragment";
            try {
                const color = shade({ kind: fragmentKinds[Number(readUInt(arena, at, type, "kind"))],
                    objectId: readUInt(arena, at, type, "object_id"), primitiveId: readUInt(arena, at, type, "primitive_id"),
                    sample: readCellPoint(arena, field(arena, at, type, "sample")), depth: readDouble(arena, at, type, "depth"),
                    view: readVector(arena, field(arena, at, type, "view")), normal: readVector(arena, field(arena, at, type, "normal")),
                    weights: readVector(arena, field(arena, at, type, "weights")), uv: readUV(arena, field(arena, at, type, "uv")),
                    color: readColor(arena, field(arena, at, type, "color")) });
                if (color instanceof Promise)
                    throw new TypeError("A fragment shade must return synchronously");
                if (color === undefined)
                    return undefined;
                const out = arena.value("NtRgba");
                writeColor(arena, out, color);
                frame.writeOutput(1, out, arena.api.size("NtRgba"));
            }
            catch (cause) {
                report({ phase: "modelShade", cause });
                const result = arena.value("NtResult");
                arena.setUnsigned(result, arena.api.size("NtResult"), 9n);
                return frame.returnValue(result);
            }
            return undefined;
        },
    });
}
function meshOutput(arena, out) {
    const vBase = arena.pointer(field(arena, out, dataType, "vertices")), fBase = arena.pointer(field(arena, out, dataType, "faces"));
    const vStride = arena.api.size(vertexType), fStride = arena.api.size(faceType), indexSize = arena.api.size("uint32_t");
    const vertices = Array.from({ length: Number(readUInt(arena, out, dataType, "vertex_count")) }, (_, i) => {
        const address = vBase + i * vStride;
        return { position: readVector(arena, field(arena, address, vertexType, "position")),
            uv: readUV(arena, field(arena, address, vertexType, "uv")) };
    });
    const faces = Array.from({ length: Number(readUInt(arena, out, dataType, "face_count")) }, (_, i) => {
        const address = fBase + i * fStride, start = field(arena, address, faceType, "indices");
        const index = (j) => Number(arena.unsigned(start + j * indexSize, indexSize));
        return { indices: [index(0), index(1), index(2)], primitiveId: readUInt(arena, address, faceType, "primitive_id") };
    });
    const colors = (name, count) => {
        const base = arena.pointer(field(arena, out, dataType, name)), size = arena.api.size("NtRgba");
        return base ? Array.from({ length: count }, (_, i) => readColor(arena, base + i * size)) : undefined;
    };
    const vertexColors = colors("vertex_colors", vertices.length), faceColors = colors("face_colors", faces.length);
    return { vertices, faces, ...(vertexColors ? { vertexColors } : {}), ...(faceColors ? { faceColors } : {}) };
}
function writeTexture(arena, entry, texture, failure) {
    const { pixels, size, stride = 0, filter = "nearest", horizontal = 0, vertical = 0 } = texture;
    const colorSize = arena.api.size("NtRgba"), count = checkedCount(pixels.length, colorSize, failure);
    const colors = count ? arena.allocate(count * colorSize) : 0;
    for (let i = 0; i < count; i++)
        writeColor(arena, colors + i * colorSize, pixels[i]);
    const type = "NtImageView", image = arena.value(type), instance = "NtSpatialMeshInstance";
    arena.setPointer(field(arena, image, type, "pixels"), colors);
    const { columns, rows } = size;
    writeSize(arena, field(arena, image, type, "size"), { columns, rows });
    writeUInt(arena, image, type, "stride", uint32(stride === 0 ? columns : stride));
    writeUInt(arena, image, type, "count", BigInt(count));
    if (filter !== "nearest" && filter !== "bilinear")
        throw failure(1);
    const sampling = field(arena, entry, instance, "sampling");
    writeUInt(arena, sampling, "NtImageSampling", "filter", filter === "nearest" ? 0n : 1n);
    writeUInt(arena, sampling, "NtImageSampling", "horizontal", uint32(horizontal));
    writeUInt(arena, sampling, "NtImageSampling", "vertical", uint32(vertical));
    arena.setPointer(field(arena, entry, instance, "texture"), image);
}
function rasterOptions(arena, options, failure, host) {
    const type = "NtSpatialRasterOptions", input = arena.value(type);
    const { projection, camera, samples, background, sampleLimit = 0, triangleLimit = 0 } = options;
    for (const [kind, items] of [["lines", options.lines], ["points", options.points]]) {
        if (!items?.length)
            continue;
        arena.setPointer(field(arena, input, type, kind), geometryArray(arena, kind, items, failure));
        writeUInt(arena, input, type, kind === "lines" ? "line_count" : "point_count", BigInt(items.length));
    }
    if (options.light)
        writeLight(arena, field(arena, input, type, "light"), options.light);
    writeUInt(arena, input, type, "layers", uint32(options.layers ?? 0));
    if (options.composite) {
        if (!host)
            throw failure(7);
        arena.setPointer(field(arena, input, type, "composite"), arena.pointer(host.composite(arena, options.composite)));
    }
    writeProjection(arena, field(arena, input, type, "projection"), projection, failure);
    if (camera !== undefined)
        arena.setPointer(field(arena, input, type, "camera"), arena.pointer(cameraPointer(arena, camera)));
    writeSize(arena, field(arena, input, type, "samples"), samples);
    writeColor(arena, field(arena, input, type, "background"), background);
    writeUInt(arena, input, type, "sample_limit", uint32(sampleLimit));
    writeUInt(arena, input, type, "triangle_limit", uint32(triangleLimit));
    return pointer(arena, input);
}
function sampleOutput(arena, address) {
    const type = "NtSpatialRasterSample";
    return { color: readColor(arena, field(arena, address, type, "color")),
        owner: readUInt(arena, address, type, "owner"), covered: readUInt(arena, address, type, "covered") !== 0n,
        objectId: readUInt(arena, address, type, "object_id"), primitiveId: readUInt(arena, address, type, "primitive_id"),
        depth: readDouble(arena, address, type, "depth"), uv: readUV(arena, field(arena, address, type, "uv")) };
}
export function spatialMeshBindings(raw, failure, createFrame, host) {
    const meshes = new WeakMap();
    const rasters = new WeakMap();
    const resolve = (map, value) => {
        const owner = map.get(value);
        if (!owner)
            throw failure(1);
        return owner.active();
    };
    function createMesh(name, input) {
        return raw.withArena(arena => {
            const out = arena.value("pointer");
            const args = input(arena);
            arena.result(name, pointer(arena, 0), ...(Array.isArray(args) ? args : [args]), pointer(arena, out));
            const owner = nativeOwner(raw, arena.pointer(out), "nt_spatial_mesh_destroy", failure);
            const mesh = Object.freeze({
                data() {
                    return raw.withArena(arena => {
                        const out = arena.value(dataType);
                        arena.result("nt_spatial_mesh_data", pointer(arena, owner.active()), pointer(arena, out));
                        return meshOutput(arena, out);
                    });
                },
                close: owner.close,
            });
            meshes.set(mesh, owner);
            return mesh;
        });
    }
    function ownRaster(address) {
        const owner = nativeOwner(raw, address, "nt_spatial_raster_destroy", failure);
        const size = (name) => raw.withArena(arena => readSize(arena, arena.call(name, pointer(arena, owner.active()))));
        const raster = Object.freeze({
            get size() { return size("nt_spatial_raster_size"); },
            get cellSize() { return size("nt_spatial_raster_cell_size"); },
            sample(position) {
                return raw.withArena(arena => {
                    const at = cellSlot(arena, position), out = arena.value("NtSpatialRasterSample");
                    arena.result("nt_spatial_raster_sample", pointer(arena, owner.active()), at, pointer(arena, out));
                    return sampleOutput(arena, out);
                });
            },
            cellHit(cell) {
                return raw.withArena(arena => {
                    const type = "NtSpatialCellHit", at = cellSlot(arena, cell), out = arena.value(type), found = arena.value("_Bool");
                    arena.result("nt_spatial_raster_cell_hit", pointer(arena, owner.active()), at, pointer(arena, found), pointer(arena, out));
                    if (arena.unsigned(found, arena.api.size("_Bool")) === 0n)
                        return undefined;
                    return { samplePosition: readCellPoint(arena, field(arena, out, type, "sample_position")),
                        sample: sampleOutput(arena, field(arena, out, type, "sample")) };
                });
            },
            frame(mode) {
                return raw.withArena(arena => {
                    const out = arena.value("pointer");
                    if (typeof mode === "string") {
                        arena.result("nt_spatial_raster_frame", pointer(arena, owner.active()), samplingSlot(arena, mode, failure), pointer(arena, 0), pointer(arena, out));
                    }
                    else {
                        const settings = arena.value("NtSampleOptions");
                        writeSampleOptions(arena, settings, mode, failure);
                        arena.result("nt_spatial_raster_frame_with", pointer(arena, owner.active()), settings, pointer(arena, 0), pointer(arena, out));
                    }
                    return createFrame(arena.pointer(out));
                });
            },
            close: owner.close,
        });
        rasters.set(raster, owner);
        return raster;
    }
    const methods = {
        createMesh: data => createMesh("nt_spatial_mesh_create", arena => meshInput(arena, data, failure)),
        decodeOBJ: (source, options) => options === undefined
            ? createMesh("nt_spatial_mesh_decode_obj", arena => arena.byteView(source))
            : createMesh("nt_spatial_mesh_decode_obj_with", arena => {
                const settings = arena.value("NtSpatialObjOptions");
                writeUInt(arena, settings, "NtSpatialObjOptions", "strict_polygons", options.strictPolygons ? 1n : 0n);
                // Two arguments precede the output: the source and the options.
                return [arena.byteView(source), pointer(arena, settings)];
            }),
        rasterize(options, instances) {
            const failures = [];
            const shade = options.shade ? spatialShade(raw, options.shade, failure => failures.push(failure)) : undefined;
            try {
                return raster(options, instances, shade);
            }
            catch (cause) {
                if (failures.length)
                    throw host.callError(cause instanceof Error ? cause : null, failures);
                throw cause;
            }
            finally {
                shade?.close();
            }
        },
    };
    function raster(options, instances, shade) {
        return raw.withArena(arena => {
            const type = "NtSpatialMeshInstance", stride = arena.api.size(type), count = checkedCount(instances.length, stride, failure);
            const input = rasterOptions(arena, options, failure, host), entries = count ? arena.allocate(count * stride) : 0;
            if (shade) {
                const native = arena.pointer(input);
                arena.setPointer(field(arena, native, "NtSpatialRasterOptions", "shade"), shade.function("NtSpatialRasterOptions.shade"));
                arena.setPointer(field(arena, native, "NtSpatialRasterOptions", "shade_user"), shade.context);
            }
            const sources = [];
            for (let i = 0; i < count; i++) {
                const address = entries + i * stride;
                const { mesh, transform, objectId, owner, tint, texture } = instances[i];
                sources.push(mesh);
                if (transform !== undefined)
                    arena.setPointer(field(arena, address, type, "transform"), arena.pointer(transformPointer(arena, transform, failure)));
                writeUInt(arena, address, type, "object_id", uint64(objectId));
                writeUInt(arena, address, type, "owner", uint64(owner));
                writeColor(arena, field(arena, address, type, "tint"), tint);
                if (texture !== undefined)
                    writeTexture(arena, address, texture, failure);
            }
            // All caller fields have been read. Resolve the live owners before C reads any handles.
            for (let i = 0; i < count; i++) {
                arena.setPointer(field(arena, entries + i * stride, type, "mesh"), resolve(meshes, sources[i]));
            }
            const out = arena.value("pointer");
            arena.result("nt_spatial_rasterize", pointer(arena, 0), input, pointer(arena, entries), sizeSlot(arena, count), pointer(arena, out));
            return ownRaster(arena.pointer(out));
        });
    }
    return {
        methods,
        /** Keep a mesh's native object alive while a mount borrows it. */
        retainMesh(mesh) {
            const owner = meshes.get(mesh);
            if (!owner)
                throw failure(1);
            const release = owner.retain();
            return { address: owner.active(), release };
        },
        paint(raster, context, origin, mode, borrow) {
            raw.withArena(arena => {
                const at = cellSlot(arena, origin);
                if (typeof mode === "string") {
                    const settings = samplingSlot(arena, mode, failure);
                    borrow();
                    arena.result("nt_spatial_raster_paint", pointer(arena, resolve(rasters, raster)), pointer(arena, context), at, settings);
                }
                else {
                    const settings = arena.value("NtSampleOptions");
                    writeSampleOptions(arena, settings, mode, failure);
                    borrow();
                    arena.result("nt_spatial_raster_paint_with", pointer(arena, resolve(rasters, raster)), pointer(arena, context), at, settings);
                }
            });
        },
    };
}
