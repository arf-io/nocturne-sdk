// The three old projects as the old Workshop compiles them: each preset of
// native/bindings/typescript/composition_presets.mjs through projectPlan.
// usage: node catalog_projects.mjs <old tree>  (prints {id: plan} as JSON)
const root = process.argv[2];
const {createPreset} = await import(`${root}/native/bindings/typescript/composition_presets.mjs`);
const {projectPlan} = await import(`${root}/native/bindings/typescript/composition_project.mjs`);
const out = {};
for (const id of ['signal-desk', 'flight-deck', 'tidal-console']) {
    const preset = createPreset(id);
    out[id] = {...projectPlan(preset), preset};
}
process.stdout.write(JSON.stringify(out));
