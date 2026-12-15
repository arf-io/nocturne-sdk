// The WASM module renders every catalogue entry byte for byte as the
// native scene-json runner does: same document, same sample time, same dump
// style, compared on every cell's x, y, scalar, fg and bg.
//
//   node --test gallery/test/*.test.mjs
//
// NOCTURNE_GALLERY_WASM: the module (default build-gallery/wasm/nocturne.wasm)
// SCENE_JSON_DIR: the native runners (default build-scene), built from
// examples/scene-json against a native install (tools/gallery/build.mjs native).
import {test} from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {compileNocturne, Scene} from '../web/nocturne.mjs';
import {catalogSeed, documentSize, playDocument} from '../web/player.mjs';
import {differing, nativeDump} from './compare.mjs';
import {paths} from './paths.mjs';

const {repo, wasm, runners} = paths();
const catalogue = JSON.parse(readFileSync(join(repo, 'gallery', 'catalogue.json'), 'utf8'));
const module = await compileNocturne(readFileSync(wasm));
const scratch = mkdtempSync(join(tmpdir(), 'nocturne-parity-'));
process.on('exit', () => rmSync(scratch, {recursive: true, force: true}));

const native = (entry, timeMs) => nativeDump(runners, repo, entry, timeMs, scratch);

export async function wasmDump(entry, timeMs) {
    const doc = JSON.parse(readFileSync(join(repo, entry.document), 'utf8'));
    const [columns, rows] = documentSize(doc);
    const scene = await Scene.create(module, columns, rows, {catalog: catalogSeed(doc)});
    try {
        const playback = playDocument(scene, doc, {timeMs});
        const failed = playback.log.filter(r => !r.ok);
        return {tsv: scene.render().tsv(entry.check.dumpStyle), failed};
    } finally { scene.destroy(); }
}

let compared = 0, cells = 0;
for (const entry of catalogue.entries) {
    if (!entry.check) continue;
    test(`${entry.id} renders the native runner's cells`, async () => {
        assert.ok(entry.check.samplesMs.length >= 2, 'at least two sample times');
        for (const t of entry.check.samplesMs) {
            const {tsv, failed} = await wasmDump(entry, t);
            const d = differing(native(entry, t), tsv);
            assert.deepEqual(failed, [], `steps failed at ${t} ms`);
            assert.equal(d.differing.length, 0, `${entry.id} at ${t} ms: ${d.differing.length} of ${d.cells} cells differ, ` +
                         `first ${JSON.stringify(d.first)}`);
            compared++;
            cells += d.cells;
        }
    });
}
test('summary', {concurrency: false}, () => {
    console.log(`# ${compared} renders, ${cells} cells, byte-identical to the native runner`);
});
