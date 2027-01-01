import assert from 'node:assert/strict';
import { linkSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';
import { runInNewContext } from 'node:vm';
import { convert } from './convert.mjs';

const read = file => readFileSync(new URL(file, import.meta.url), 'utf8');
const rect = (id, x, y) => ({ id, type: 'RECTANGLE', x, y, width: 16, height: 16 });
const frame = (...children) => ({ id: 'root', type: 'FRAME', width: 320, height: 120, children });

test('REST canvas coordinates and parent-local data produce identical code, including floating offsets', () => {
    const local = frame({ ...rect('badge', 8, 24), layoutPositioning: 'ABSOLUTE' });
    Object.assign(local, { paddingLeft: 12, paddingTop: 16, layoutMode: 'HORIZONTAL' });
    const rest = {
        ...local, absoluteBoundingBox: { x: -120, y: 205, width: 320, height: 120 },
        children: [{ id: 'badge', type: 'RECTANGLE', layoutPositioning: 'ABSOLUTE',
                     absoluteBoundingBox: { x: -112, y: 229, width: 16, height: 16 } }]
    };
    const generated = convert({ nodes: { root: { document: rest } } });
    assert.deepEqual(generated, convert(local));
    assert.match(generated.header, /layout.floating = true/);
    assert.ok(generated.header.includes('layout.position = {-4.0f, 8.0f}'));
    assert.ok(generated.header.includes('{"badge", {8.0f, 24.0f, 16.0f, 16.0f}}'));
});

test('native mappings consume the instance subtree and keep layout', () => {
    const document = { ...frame({ ...rect('a', 0, 0), type: 'INSTANCE', layoutSizingHorizontal: 'FILL',
                                 children: [rect('internal', 1, 2)] }), layoutMode: 'VERTICAL' };
    const { header, warnings } = convert({ document, controls: { a: { type: 'Checkbox', checked: true, text: 'On' } } });
    assert.deepEqual(warnings, []);
    assert.ok(header.includes('Add<Checkbox>("On", true)'));
    assert.ok(header.includes('layout.Size(Length::Fill(), 16.0f)'));
    assert.ok(!header.includes('internal'));
});

test('one component mapping serves multiple instances with individual overrides', () => {
    const item = (id, x) => ({ ...rect(id, x, 0), type: 'INSTANCE', componentId: 'switch' });
    const { header, warnings } = convert({
        document: frame(item('a', 0), item('b', 60), rect('device', 0, 40), rect('search', 0, 80)),
        controlDefaults: { switch: { type: 'Toggle', checked: false, text: 'Music' } },
        controls: {
            b: { checked: true, text: 'Speech' },
            device: { type: 'ComboBox', items: ['One', 'Two'], selected: 1, accessibleName: 'Device' },
            search: { type: 'TextBox', placeholder: 'Search', accessibleName: 'Find device' }
        }
    });
    assert.deepEqual(warnings, []);
    assert.ok(header.includes('Add<Toggle>("Music", false)'));
    assert.ok(header.includes('Add<Toggle>("Speech", true)'));
    assert.ok(header.includes('Add<ComboBox>(std::vector<std::string>{"One", "Two"}, 1)'));
    assert.ok(header.includes('Add<TextBox>("", "Search")'));
});

test('hidden nodes disappear, unsupported art remains measurable and flagged', () => {
    const { header, warnings } = convert(frame({ visible: false }, { ...rect('star', 5, 6), type: 'VECTOR' },
        { ...rect('photo', 9, 0), fills: [{ type: 'IMAGE' }] }));
    assert.equal(warnings.length, 2);
    assert.match(warnings[0], /star.*VECTOR/);
    assert.match(warnings[1], /photo.*IMAGE/);
    assert.ok(header.includes('id = "star"'));
});

test('preserves quotes, Cyrillic, newlines and literal backslash-u sequences', () => {
    const text = { ...rect('a"b', 0, 0), type: 'TEXT', characters: 'Привет "x"\n\\u0001' };
    const { header } = convert(frame(text));
    assert.ok(header.includes('id = "a\\"b"'));
    assert.ok(header.includes('Add<Label>("Привет \\"x\\"\\012\\\\u0001")'));
});

test('rejects ambiguous selections, stale maps, invalid dimensions, repeated IDs and unsafe enums', () => {
    assert.throws(() => convert({ nodes: { a: {}, b: {} } }), /exactly one/);
    assert.throws(() => convert({ document: frame(), controls: { missing: {} } }), /Unused/);
    assert.throws(() => convert(frame(rect('a', '1; bad', 0))), /Invalid number/);
    assert.throws(() => convert(frame(rect('a', 0, 0), rect('a', 8, 0))), /duplicate/);
    assert.throws(() => convert({ ...frame(), layoutMode: 'HORIZONTAL', primaryAxisAlignItems: 'constructor' }), /Unsupported/);
    assert.throws(() => convert({ document: frame(), controls: { root: { type: 'Slider', value: 2 } } }), /range/);
});

test('sample frame is deterministic and needs no unresolved assets', () => {
    const sample = JSON.parse(read('audio.json'));
    const output = convert(sample);
    assert.deepEqual(output.warnings, []);
    assert.deepEqual(convert(sample), output);
    const calls = [...output.header.matchAll(/(BuildRow_\w+)\(.+?, "(?:4|5):0"/g)];
    assert.equal(calls.length, 2);
    assert.equal(calls[0][1], calls[1][1]);
});

test('CLI protects originals, hard links and reports, including on strict failure', t => {
    const dir = mkdtempSync(join(tmpdir(), 'idex-test-'));
    t.after(() => rmSync(dir, { recursive: true, force: true }));
    const cli = fileURLToPath(new URL('convert.mjs', import.meta.url));
    const run = (...args) => spawnSync(process.execPath, [cli, 'input.json', ...args], { cwd: dir, encoding: 'utf8' });
    const original = JSON.stringify(frame({ ...rect('art', 0, 0), type: 'VECTOR' }));
    const src = join(dir, 'input.json');
    writeFileSync(src, original);
    linkSync(src, join(dir, 'alias.h'));
    for (const args of [['input.json'], ['alias.h'], ['out.h', '--report', 'input.json'], ['out.h', '--report', 'out.h']]) {
        assert.match(run(...args).stderr, /distinct/);
        assert.equal(readFileSync(src, 'utf8'), original);
    }
    writeFileSync(join(dir, 'out.h'), 'last good');
    assert.equal(run('out.h', '--strict', '--report', 'report.json').status, 1);
    assert.deepEqual(JSON.parse(readFileSync(join(dir, 'report.json'))).missing, ['art']);
    assert.equal(readFileSync(join(dir, 'out.h'), 'utf8'), 'last good');
    writeFileSync(join(dir, 'map.json'), '{"fonts":{"Face 400":"missing.ttf"}}');
    assert.match(run('out.h', '--map', 'map.json').stderr, /Missing asset for Face 400/);
    writeFileSync(join(dir, 'map.json'), '{"images":{"photo":"out.h"}}');
    assert.match(run('out.h', '--map', 'map.json').stderr, /distinct/);
    assert.equal(readFileSync(join(dir, 'out.h'), 'utf8'), 'last good');
});

test('real MCP node shape and REST wrapper agree, missing nodes fail', () => {
    const root = frame(rect('one', 5, 6));
    assert.deepEqual(convert({ nodes: { root } }), convert({ nodes: { root: { document: root } } }));
    assert.throws(() => convert({ nodes: { root: null } }), /Missing/);
    assert.notEqual(convert(root).report.namespace, convert(frame()).report.namespace);
});

test('mapping, unused library IDs, replaced descendants and lost art have distinct reports', () => {
    const instance = { ...rect('a', 0, 0), type: 'INSTANCE', componentId: 'btn', children: [
        { ...rect('inner', 1, 1), children: [rect('leaf', 0, 0)] }] };
    const document = frame(instance, { ...rect('art', 10, 0), type: 'VECTOR' }, { ...rect('b', 60, 0), name: 'Button' });
    const library = { controlDefaults: { btn: { type: 'Button', text: 'Open' }, unused: {} } };
    const { report } = convert({ document, controls: { a: { enabled: false } } }, library);
    assert.equal(report.source, 6);
    assert.equal(report.retained, 4);
    assert.deepEqual(report.replacements, { inner: 'a', leaf: 'a' });
    assert.deepEqual(report.missing, ['art']);
    assert.deepEqual(report.unusedDefaults, ['unused']);
    assert.deepEqual(report.matchedDefaults, ['btn']);
    assert.ok(report.issues.some(i => i.id === 'b' && /unmapped/.test(i.message)));
    assert.throws(() => convert({ document, controls: { a: { enabled: 'false' } } }, library), /a: enabled/);
});

test('tags preserve overrides and reject unknown action or style references', () => {
    const document = frame({ ...rect('s', 0, 0), name: 'ideX/Toggle/on: Sound' });
    const { header } = convert({ document, controls: { s: { enabled: false } } });
    assert.match(header, /Add<Toggle>\("Sound", true\)/);
    assert.match(header, /enabled = false/);
    assert.throws(() => convert({ document, preview: { actions: [{ op: 'click', id: 'no' }] } }), /Unknown action/);
    assert.throws(() => convert({ document, controls: { s: { states: { hover: 'missing' } } } }), /unknown style/);
});

test('font, mixed styles, SVG and raster mappings keep diagnostics by layer', () => {
    const text = { ...rect('text', 1, 1), type: 'TEXT', characters: 'Hello', style: { fontFamily: 'A' },
        characterStyleOverrides: [0, 1] };
    const art = { ...rect('art', 20, 1), type: 'VECTOR', fills: [{ type: 'SOLID', color: { r: 0, g: 1, b: 0 } }],
        fillGeometry: [{ path: 'M0 0L10 1L0 10Z' }] };
    const photo = { ...rect('photo', 40, 1), fills: [{ type: 'IMAGE', imageRef: 'asset' }] };
    const { header, report } = convert(frame(text, art, photo), { fonts: { 'A 400': 'a.ttf' }, images: { asset: 'a.png' } });
    assert.match(header, /Font::LoadFromFile\("a.ttf"\)/);
    assert.match(header, /Add<SvgIcon>/);
    assert.match(header, /Add<Image>\("a.png"/);
    assert.deepEqual(report.missing, []);
    assert.deepEqual(report.issues.map(i => i.id), ['text', 'photo']);
});

test('the plugin UI exposes downloadable JSON and PNG and maps the matching variant family', async () => {
    const links = [], blobs = [], notes = [];
    const ui = { window: {}, Blob, URL: { createObjectURL(blob) { blobs.push(blob); return 'blob:test'; } },
        document: { createElement: () => ({}), getElementById: () => ({ appendChild: link => links.push(link) }) } };
    const variants = ['State=Default, Size=S', 'Size=S, State=Hovered', 'State=Hover, Size=L'].map((name, i) =>
        ({ id: 'v' + i, name, cornerRadius: i + 1 }));
    const parent = { id: 'set', type: 'COMPONENT_SET', exportAsync: async () => ({ document: { children: variants } }) };
    const document = { ...rect('button', 0, 0), name: 'ideX/Button: Save', type: 'INSTANCE', componentId: 'v0' };
    const node = { ...document, getMainComponentAsync: async () => ({ parent }), exportAsync: async opts => {
        if (opts.format === 'JSON_REST_V1') return { document };
        assert.equal(opts.constraint.value, 1);
        assert.equal(opts.useAbsoluteBounds, true);
        return new Uint8Array([1, 2, 3]);
    } };
    const figma = { currentPage: { selection: [node] }, notify: message => notes.push(message),
        showUI: html => runInNewContext(html.match(/<script>([\s\S]+?)<\/script>/)[1], ui),
        ui: { postMessage: pluginMessage => ui.window.onmessage({ data: { pluginMessage } }) } };
    await runInNewContext(read('export.js'), { figma });
    assert.deepEqual(links.map(l => l.download), ['frame.json', 'frame.png']);
    assert.deepEqual([...new Uint8Array(await blobs[1].arrayBuffer())], [1, 2, 3]);
    const { header } = convert(JSON.parse(await blobs[0].text()));
    assert.match(header, /IsHovered/);
    assert.match(header, /Radius\(2.0f\)/);
    assert.doesNotMatch(header, /Radius\(3.0f\)/);
    node.exportAsync = async opts => {
        if (opts.format === 'PNG') throw new Error('test');
        return { document };
    };
    await runInNewContext(read('export.js'), { figma });
    assert.equal(links.length, 3);
    assert.match(notes[0], /PNG unavailable/);
});

test('exporter passes a single document and PNG to its UI, and rejects multiple selections', async () => {
    const messages = [], closed = [];
    const document = frame();
    const node = { name: 'Audio', exportAsync: async options =>
        options.format === 'JSON_REST_V1' ? { document } : new Uint8Array([1, 2]) };
    const figma = { currentPage: { selection: [node] }, showUI() {}, closePlugin: s => closed.push(s),
                    ui: { postMessage: m => messages.push(m) } };
    await runInNewContext(read('export.js'), { figma });
    assert.deepEqual(convert(JSON.parse(messages[0].data)), convert(document));
    assert.equal(messages[1].filename, 'frame.png');
    figma.currentPage.selection.push(node);
    await runInNewContext(read('export.js'), { figma });
    assert.equal(closed.length, 1);
    assert.equal(messages.length, 2);
});

const navigation = () => ({
    frame: JSON.parse(read('./tests/navigation/frame.json')),
    map: JSON.parse(read('./tests/navigation/map.json'))
});

test('MCP navigation keeps all layers, accessible native buttons and portable per-layer paint', () => {
    const { frame, map } = navigation();
    const { header, report } = convert(frame, map);
    assert.deepEqual([report.source, report.retained, report.missing, report.issues], [8, 8, [], []]);
    assert.deepEqual(report.compactRows, ['1:2']);
    assert.equal(report.skins.length, 7);
    assert.equal(header.match(/Add<CaptionButton>/g).length, 4);
    assert.equal(header.match(/Add<Image>/g).length, 2);
    assert.equal(header.match(/Op::ExpectClicks/g).length, 8);
    assert.match(header, /transparent = true/);
    assert.doesNotMatch(header, /reference\.png|Texture::FromFile/);
    for (const layer of Object.values(map.skins)) {
        const bytes = Buffer.from(layer.corners ?? layer, 'base64');
        assert.ok(bytes.readUInt32BE(16) <= 83 && bytes.readUInt32BE(20) <= 60);
    }
});

test('MCP and REST vector paths render the same SVG without the optional paint cache', () => {
    const { frame } = navigation();
    const vector = frame.document.children[0].children[1];
    const plugin = convert(frame);
    assert.match(plugin.header, /Add<SvgIcon>/);
    assert.deepEqual(plugin.report.missing, []);
    vector.fillGeometry = vector.fillGeometry.map(({ data, windingRule }) => ({ path: data, windingRule }));
    assert.deepEqual(convert(frame), plugin);
});

test('reject stale skins, incompatible rows, wrong PNG bounds and a full frame used as corners', () => {
    const { frame, map } = navigation();
    const withSkins = skins => convert(frame, { ...map, skins: { ...map.skins, ...skins } });
    assert.throws(() => withSkins({ '1:8': map.skins['1:9'] }), /83x24/);
    assert.throws(() => withSkins({ '1:8': 'garbage' }), /PNG/);
    assert.throws(() => withSkins({ gone: map.skins['1:9'] }), /Unused skin/);
    const reference = readFileSync(new URL('./tests/navigation/reference.png', import.meta.url));
    assert.throws(() => withSkins({ '1:2': { corners: reference.toString('base64') } }), /40x40/);
    assert.throws(() => convert(frame, { ...map, compactRows: ['1:6'] }), /horizontal row/);
    map.controls['1:6'].text = 'Renamed';
    assert.throws(() => convert(frame, map), /caption differs/);
});

test('navigation and click assertions accept only button IDs and nonnegative integral counts', () => {
    const { frame, map } = navigation();
    const preview = options => convert(frame, { ...map, preview: options });
    assert.throws(() => preview({ transparent: 1 }), /boolean/);
    assert.throws(() => preview({ navigation: ['1:6', '1:6'] }), /distinct/);
    assert.throws(() => preview({ navigation: ['1:4'] }), /button/);
    for (const [id, value] of [['1:3', 1], ['1:6', -1], ['1:6', 0.1]]) {
        assert.throws(() => preview({ actions: [{ op: 'expectClicks', id, value }] }), /click count/);
    }
});
