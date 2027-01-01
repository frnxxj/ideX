import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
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
