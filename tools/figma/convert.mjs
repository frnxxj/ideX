// Convert one Figma frame into a retained ideX tree. No network or npm dependencies.
import { readFileSync, statSync, writeFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { resolve, dirname } from 'node:path';
import { pathToFileURL } from 'node:url';

function requireValue(ok, message) {
    if (!ok) throw new Error(message);
}

// Only validated numbers, quoted strings and allow-listed enums enter C++.
function num(value) {
    requireValue(Number.isFinite(value) && Math.abs(value) <= 1e9, 'Invalid number: ' + value);
    return value;
}
function f(value) {
    const s = String(num(value));
    return /[.e]/i.test(s) ? s + 'f' : s + '.0f';
}
function str(value) {
    requireValue(typeof value === 'string' && !value.includes('\0'), 'Expected text without NUL');
    return '"' + value.replace(/["\\\x01-\x1f]/g, ch =>
        ch === '"' || ch === '\\' ? '\\' + ch : '\\' + ch.charCodeAt(0).toString(8).padStart(3, '0')) + '"';
}
function choice(map, key) {
    requireValue(Object.hasOwn(map, key), 'Unsupported value: ' + key);
    return map[key];
}
const visible = items => (items ?? []).filter(item => item.visible !== false);
const point = p => `{${f(p.x)}, ${f(p.y)}}`;
function color(c, opacity = 1) {
    return `Color(${[c.r, c.g, c.b, num(c.a ?? 1) * num(opacity)].map(f).join(', ')})`;
}

function readBox(node, parent) {
    const b = node.absoluteBoundingBox ?? node;
    const local = !node.absoluteBoundingBox;
    const x = num(b.x ?? (parent ? undefined : 0)) + (local && parent ? parent.x : 0);
    const y = num(b.y ?? (parent ? undefined : 0)) + (local && parent ? parent.y : 0);
    const width = num(b.width), height = num(b.height);
    requireValue(width >= 0 && height >= 0, 'Negative size');
    return { x, y, width, height };
}

function length(n, axis, parent, size) {
    if (!parent?.flow || n.layoutPositioning === 'ABSOLUTE') return f(size);
    const main = (axis === 'Horizontal') === parent.row;
    let mode = n['layoutSizing' + axis];
    if (!mode && (main ? n.layoutGrow === 1 : n.layoutAlign === 'STRETCH')) mode = 'FILL';
    const ownMain = (axis === 'Horizontal') === (n.layoutMode === 'HORIZONTAL');
    if (!mode && ['HORIZONTAL', 'VERTICAL'].includes(n.layoutMode) &&
        (ownMain ? n.primaryAxisSizingMode : n.counterAxisSizingMode) === 'AUTO') mode = 'HUG';
    return choice({ FIXED: f(size), FILL: 'Length::Fill()', HUG: 'Length::Auto()' }, mode ?? 'FIXED');
}

function layout(n, box, parent, set) {
    const w = length(n, 'Horizontal', parent, box.width);
    const h = length(n, 'Vertical', parent, box.height);
    set(`layout.Size(${w}, ${h})`);
    for (const key of ['minWidth', 'maxWidth', 'minHeight', 'maxHeight'])
        if (n[key] != null) set(`layout.${key} = ${f(n[key])}`);

    if (parent && (!parent.flow || n.layoutPositioning === 'ABSOLUTE')) {
        if (parent.flow) set('layout.floating = true');
        const x = box.x - parent.x - parent.left, y = box.y - parent.y - parent.top;
        set(`layout.position = ${point({ x, y })}`);
    }
}

function container(n, box, set, warn) {
    const row = n.layoutMode === 'HORIZONTAL';
    const flow = row || n.layoutMode === 'VERTICAL';
    const padding = ['Left', 'Top', 'Right', 'Bottom'].map(side => num(n['padding' + side] ?? 0));
    if (padding.some(Boolean)) set(`layout.Padding(EdgeInsets(${padding.map(f).join(', ')}))`);
    if (n.clipsContent) set('clipChildren = true');
    if (flow) {
        const align = { MIN: 'Start', CENTER: 'Center', MAX: 'End' };
        const justify = choice({ ...align, SPACE_BETWEEN: 'SpaceBetween' }, n.primaryAxisAlignItems ?? 'MIN');
        const cross = n.counterAxisAlignItems ?? 'MIN';
        if (cross === 'BASELINE') warn('Baseline alignment approximated by Start');
        set(row ? 'layout.Row()' : 'layout.Column()');
        set('layout.align = Align::' + choice(align, cross === 'BASELINE' ? 'MIN' : cross));
        if (justify !== 'Start') set('layout.justify = Justify::' + justify);
        if (n.itemSpacing && justify !== 'SpaceBetween') set(`layout.gap = ${f(n.itemSpacing)}`);
        if (n.layoutWrap === 'WRAP') warn('Wrap requires explicit rows or columns');
    } else {
        if (n.layoutMode && n.layoutMode !== 'NONE') warn('Using absolute positions for ' + n.layoutMode);
        if (n.children?.length) set('layout.mode = LayoutMode::Absolute');
    }
    return { ...box, left: padding[0], top: padding[1], row, flow };
}

function characters(n, warn) {
    const text = n.characters;
    switch ((n.style ?? n).textCase) {
    case 'UPPER': return text.toUpperCase();
    case 'LOWER': return text.toLowerCase();
    case 'TITLE': return text.replace(/\p{L}[\p{L}\p{M}]*/gu, word =>
        word[0].toUpperCase() + word.slice(1).toLowerCase());
    case undefined: case 'ORIGINAL': return text;
    default: warn('Review unsupported text case'); return text;
    }
}

function label(n, set, warn, fonts) {
    const s = n.style ?? n;
    if (s.fontSize != null) set('fontSize = ' + f(s.fontSize));
    const face = `${s.fontFamily ?? 'source'} ${s.fontWeight ?? 400}${s.italic ? ' italic' : ''}`;
    if (fonts.has(face)) set('font = ' + fonts.get(face) + '()');
    else {
        if (s.fontWeight >= 600) set('font = parent->GetTheme().BoldFont()');
        if (s.fontFamily || s.fontWeight || s.italic) warn('Theme substitution for ' + face);
    }
    if (s.lineHeightPx != null || s.letterSpacing != null || s.paragraphSpacing != null) {
        set('spacing.emplace()');
        if (s.lineHeightPx != null) set(`spacing->lineHeight = LineHeight::Px(${f(s.lineHeightPx)})`);
        if (s.letterSpacing != null) set(`spacing->letterSpacing = LetterSpacing::Px(${f(s.letterSpacing)})`);
        if (s.paragraphSpacing != null) set('spacing->paragraphSpacing = ' + f(s.paragraphSpacing));
    }
    const horizontal = s.textAlignHorizontal ?? 'LEFT';
    if (horizontal === 'JUSTIFIED') warn('Justified text falls back to left alignment');
    else set('align = TextAlign::' + choice({ LEFT: 'Left', CENTER: 'Center', RIGHT: 'Right' }, horizontal));
    set('valign = TextVAlign::' + choice({ TOP: 'Top', CENTER: 'Center', BOTTOM: 'Bottom' }, s.textAlignVertical ?? 'TOP'));
    const truncate = s.textTruncation === 'ENDING' || s.textAutoResize === 'TRUNCATE';
    if (truncate) {
        set('ellipsis = true');
        if (s.maxLines != null) {
            requireValue(Number.isInteger(s.maxLines) && s.maxLines > 0 && s.maxLines <= 100000, 'Invalid maxLines');
            set('maxLines = ' + s.maxLines);
        }
    }
    if (truncate ? s.maxLines > 1 : ['HEIGHT', 'NONE'].includes(s.textAutoResize)) set('wrap = true');
    const fills = visible(n.fills);
    if (n.fills && !fills.length) set('opacity = 0.0f');
    if (fills[0]?.type === 'SOLID') set('color = ' + color(fills[0].color, fills[0].opacity));
    if (fills.length > 1 || (fills.length && fills[0].type !== 'SOLID') ||
        n.characterStyleOverrides?.length || visible(n.effects).length || visible(n.strokes).length)
        warn('Review styled text, effects and paint manually');
}

function style(n, set, warn) {
    if (n.rectangleCornerRadii) {
        requireValue(n.rectangleCornerRadii.length === 4, 'Expected four corner radii');
        set(`style.Radius(CornerRadii(${n.rectangleCornerRadii.map(f).join(', ')}))`);
    } else if (n.cornerRadius) set(`style.Radius(${f(n.cornerRadius)})`);

    const fills = visible(n.fills);
    if (fills.length > 4) warn('Only four fills fit in BoxStyle');
    for (const p of fills.slice(0, 4)) {
        if (p.blendMode && p.blendMode !== 'NORMAL') warn('Review paint blend mode');
        if (p.type === 'SOLID') set(`style.Fill(${color(p.color, p.opacity)})`);
        else if (p.type === 'GRADIENT_LINEAR' && p.gradientHandlePositions?.length >= 2 &&
                 p.gradientStops?.length >= 2 && p.gradientStops.length <= 8) {
            const [a, b] = p.gradientHandlePositions;
            const stops = p.gradientStops.map(s => `{${f(s.position)}, ${color(s.color, p.opacity)}}`);
            set(`style.Fill(Paint::Linear(${point(a)}, ${point(b)}, {${stops.join(', ')}}).Relative())`);
        } else warn(`Supply asset or custom paint for ${p.type}`);
    }
    const strokes = visible(n.strokes);
    if (strokes.length === 1 && strokes[0].type === 'SOLID') {
        const p = strokes[0];
        const align = choice({ INSIDE: 'Inside', CENTER: 'Center', OUTSIDE: 'Outside' }, n.strokeAlign ?? 'CENTER');
        set(`style.Stroke(${color(p.color, p.opacity)}, ${f(n.strokeWeight ?? 1)}, StrokeAlign::${align})`);
    } else if (strokes.length) warn('Review multiple or non-solid strokes');
    let shadows = 0;
    for (const e of visible(n.effects)) {
        if (e.type === 'BACKGROUND_BLUR') set(`style.BackdropBlur(${f(e.radius)})`);
        else if (['DROP_SHADOW', 'INNER_SHADOW'].includes(e.type) && ++shadows <= 4) {
            set(`style.Shadow({${point(e.offset)}, ${f(e.radius)}, ${f(e.spread ?? 0)}, ${color(e.color)}, ${e.type === 'INNER_SHADOW'}, ${!e.showShadowBehindNode}})`);
        } else warn('Review effect ' + e.type);
    }
}

// Explicit replacements consume the subtree. A component name alone cannot tell us its behavior.
function control(c, parameter) {
    const text = str(c.text ?? '');
    switch (c.type) {
    case 'Button': {
        const variant = choice({ primary: 'Primary', secondary: 'Secondary', danger: 'Danger', ghost: 'Ghost' },
                               c.variant ?? 'secondary');
        return `Add<Button>(${text}, ButtonVariant::${variant})`;
    }
    case 'Toggle':
    case 'Checkbox':
        requireValue(typeof c.checked === 'boolean', 'Expected checked boolean');
        return `Add<${c.type}>(${text}, ${parameter('checked', String(c.checked), 'bool')})`;
    case 'TextBox':
        return `Add<TextBox>(${text}, ${str(c.placeholder ?? '')})`;
    case 'ComboBox': {
        const index = c.selected ?? 0;
        requireValue(Array.isArray(c.items) && Number.isInteger(index) && index >= 0 &&
                     index < c.items.length, 'Expected ComboBox items and a valid selection');
        return `Add<ComboBox>(std::vector<std::string>{${c.items.map(str).join(', ')}}, ${index})`;
    }
    case 'Slider': {
        const min = num(c.min ?? 0), max = num(c.max ?? 1), value = num(c.value);
        requireValue(min < max && min <= value && value <= max, 'Slider out of range');
        return `Add<Slider>(${f(min)}, ${f(max)}, ${f(value)})`;
    }
    default: throw new Error('Unsupported control ' + c.type);
    }
}

// Convert Figma's separate filled and outlined SVG regions without re-stroking paths.
function vector(n, box, warn) {
    const paths = [];
    for (const [geometry, paints] of [[n.fillGeometry, visible(n.fills)], [n.strokeGeometry, visible(n.strokes)]]) {
        if (!paints.length) continue;
        if (paints.length !== 1 || paints[0].type !== 'SOLID' || !geometry?.length) return;
        const p = paints[0];
        const hex = ['r', 'g', 'b'].map(k => Math.round(num(p.color[k]) * 255).toString(16).padStart(2, '0')).join('');
        for (const part of geometry) {
            const path = part.path ?? part.data; // REST vs Figma Plugin API
            if (typeof path !== 'string' || !/^[MmLlHhVvCcSsQqTtAaZz0-9eE+.,\s-]+$/.test(path)) return;
            const rule = part.windingRule === 'EVENODD' ? 'evenodd' : 'nonzero';
            const alpha = num(p.color.a ?? 1) * num(p.opacity ?? 1);
            // Figma splits crossing stroke outlines into lobes touching at a junction.
            // Tessellate those separately, keeping nested rings (holes) together.
            const rings = path.trim().split(/(?<=Z)\s*(?=M)/);
            const starts = rings.map(r => r.match(/^M\s*([-+.\deE]+)[, ]+([-+.\deE]+)/)?.slice(1).join(' '));
            const junction = geometry === n.strokeGeometry && starts.every(Boolean) &&
                             new Set(starts).size < starts.length;
            if (junction) warn('Check antialiasing and fill at the split stroke junction');
            for (const d of junction ? rings : [path])
                paths.push(`<path fill="#${hex}" fill-opacity="${alpha}" fill-rule="${rule}" d="${d}"/>`);
        }
    }
    if (!paths.length || !box.width || !box.height) return;
    return `<svg width="${box.width}" height="${box.height}" viewBox="0 0 ${box.width} ${box.height}">${paths.join('')}</svg>`;
}

const identifier = s => String(s).replace(/[^a-zA-Z0-9]+/g, '_').replace(/^_|_$/g, '') || 'Layer';
const visualStates = ['default', 'hover', 'pressed', 'focus', 'disabled'];
function stateName(n) {
    const raw = n.name?.match(/(?:^|,\s*)State\s*=\s*([^,]+)/i)?.[1]?.trim().toLowerCase();
    return new Map([['active', 'pressed'], ['hovered', 'hover'], ['focused', 'focus'],
        ['normal', 'default']]).get(raw) ?? raw;
}

function indexed(root, external = {}) {
    const all = new Map(), variants = new Map();
    function indexVariants(children) {
        const groups = new Map();
        for (const v of visible(children)) {
            const key = v.name?.split(',').map(p => p.trim()).filter(s => !/^State\s*=/i.test(s)).sort().join(',') ?? '';
            if (!groups.has(key)) groups.set(key, {});
            const group = groups.get(key);
            const state = stateName(v);
            if (visualStates.includes(state)) group[state] = v;
            variants.set(v.id, group);
        }
    }
    for (const family of Object.values(external)) indexVariants(family);
    function collect(n, parent) {
        requireValue(typeof n.id === 'string' && n.id && !all.has(n.id), 'Missing or duplicate ID: ' + n.id);
        all.set(n.id, { node: n, parent });
        if (n.type === 'COMPONENT_SET') indexVariants(n.children);
        for (const child of visible(n.children)) collect(child, n.id);
    }
    collect(root);
    return { all, variants };
}

// An explicit name tag allows mapping a design without editing its export.
// Require an initial value for switches, sliders and other stateful inputs.
function taggedControl(n) {
    const tag = n.name?.match(/^ideX\/(Button|TextBox|Toggle|Checkbox)(?:\/(on|off))?\s*:\s*(.+)$/i);
    if (!tag) return;
    const type = ['Button', 'TextBox', 'Toggle', 'Checkbox'].find(t => t.toLowerCase() === tag[1].toLowerCase());
    if (type === 'TextBox') return { type, placeholder: tag[3], accessibleName: tag[3] };
    if (type === 'Button') return { type, text: tag[3] };
    if (tag[2]) return { type, checked: tag[2].toLowerCase() === 'on', text: tag[3] };
}

function mergeMap(a, b) {
    const map = new Map(Object.entries(a ?? {}));
    for (const [id, fields] of Object.entries(b ?? {})) map.set(id, { ...map.get(id), ...fields });
    return map;
}

export function convert(input, library = {}) {
    const nodes = input.nodes && Object.values(input.nodes);
    if (nodes) requireValue(nodes.length === 1, 'Select exactly one frame');
    // REST wraps each node in {document}. figma-mcp-free returns the node itself.
    const root = nodes ? nodes[0]?.document ?? nodes[0] : input.document ?? input;
    requireValue(root && root.visible !== false, 'Missing or hidden frame');
    const origin = readBox(root);
    requireValue(origin.width > 0 && origin.height > 0, 'Empty frame');
    const { all, variants } = indexed(root, input.componentVariants);
    const rows = new Map();
    const controls = mergeMap(library.controls, input.controls);
    const defaults = mergeMap(library.controlDefaults, input.controlDefaults);
    const usedDefaults = new Set(), emitted = new Set(), replaced = new Map(), missing = new Set();
    const warnings = [], issues = [], functions = [], styles = new Map(), assets = [], fonts = new Map();
    const mapped = new Map(), expected = [], bindings = [], labels = [];
    const images = new Map(Object.entries(library.images ?? {}));
    const skins = new Map(Object.entries(library.skins ?? {}));
    const compactRows = library.compactRows ?? [];
    requireValue(Array.isArray(compactRows), 'Expected a compactRows array');
    for (const id of compactRows) {
        const node = all.get(id)?.node;
        requireValue(node?.layoutMode === 'HORIZONTAL' && visible(node.children).length &&
            (node.itemSpacing ?? 0) >= 0 && node.primaryAxisAlignItems !== 'SPACE_BETWEEN' &&
            visible(node.children).every(c => c.layoutSizingHorizontal !== 'FILL' && c.layoutGrow !== 1),
            'Expected a horizontal row of fixed or intrinsic items for ' + id);
    }
    const widgets = skins.size || compactRows.length ?
        readFileSync(new URL('./LayerWidgets.h.in', import.meta.url), 'utf8').trimEnd() : '';
    const textures = [];
    // Skin data is opt-in and comes only from the trusted mapping. Store each
    // layer separately so regenerated headers and binaries are portable.
    function skinFor(n, box, branch) {
        if (!skins.has(n.id)) return;
        const value = skins.get(n.id);
        const data = branch ? value?.corners : value;
        let { width, height } = box;
        if (branch) {
            requireValue(n.type === 'FRAME' && n.cornerRadius > 0 && !n.rectangleCornerRadii &&
                (n.opacity ?? 1) === 1 && !visible(n.effects).length && !n.cornerSmoothing &&
                visible(n.fills).length === 1 && visible(n.fills)[0].type === 'SOLID' &&
                (!visible(n.strokes).length || n.strokeAlign === 'INSIDE'), n.id + ': unsupported corner style');
            const stroke = visible(n.strokes).length ? num(n.strokeWeight) : 0;
            width = height = 2 * (Math.ceil(num(n.cornerRadius) + stroke) + 1);
            requireValue(width <= box.width && height <= box.height, n.id + ': frame too small for corners');
        }
        requireValue(typeof data === 'string' && data.length < 8 * 1024 * 1024, n.id + ': expected a small base64 PNG');
        const bytes = Buffer.from(data, 'base64');
        requireValue(width > 0 && height > 0 && width * height <= 16777216 &&
            bytes.length >= 45 && bytes.toString('base64') === data &&
            bytes.toString('ascii', 12, 16) === 'IHDR' && bytes.toString('ascii', bytes.length - 8, bytes.length - 4) === 'IEND' &&
            bytes.toString('hex', 0, 8) === '89504e470d0a1a0a' &&
            bytes.readUInt32BE(16) === width && bytes.readUInt32BE(20) === height,
            n.id + ': expected a 1x PNG of size ' + width + 'x' + height);
        const fn = 'LayerPaint_' + textures.length;
        textures.push(fn);
        const rows = [];
        for (let i = 0; i < bytes.length; i += 32)
            rows.push('        ' + bytes.subarray(i, i + 32).join(',') + ',');
        assets.push(`inline ideX::TexturePtr ${fn}() {
    static constexpr unsigned char png[] = {
${rows.join('\n')}
    };
    static const auto paint = ideX::Texture::FromMemory(png, sizeof(png));
    return paint;
}`);
        return fn + '()';
    }
    const diagnostic = (id, message, severity = 'review') => {
        issues.push({ id, severity, message });
        warnings.push(`${id} (${all.get(id)?.node.name ?? all.get(id)?.node.type ?? 'rule'}): ${message}`);
    };
    for (const [face, file] of Object.entries(library.fonts ?? {})) {
        const name = 'Font_' + identifier(face) + '_' + fonts.size;
        fonts.set(face, name);
        assets.push(`inline ideX::FontPtr ${name}() {
    static const auto font = ideX::Font::LoadFromFile(${str(file)});
    return font;
}`);
    }

    function boxStyle(n, warn) {
        const lines = [];
        style(n, line => lines.push('    box.' + line.slice('style.'.length) + ';'), warn);
        if (!lines.length) return 'ideX::ui::BoxStyle{}';
        const code = lines.join('\n');
        if (!styles.has(code)) styles.set(code, 'Style_' + identifier(n.name ?? n.id) + '_' + styles.size);
        return styles.get(code) + '()';
    }

    function addStates(n, c, body, name, warn) {
        const definitions = { ...variants.get(n.componentId), ...c.states };
        if (!Object.keys(definitions).length) return;
        const calls = new Map();
        for (const [state, source] of Object.entries(definitions)) {
            requireValue(visualStates.includes(state), n.id + ': unknown state ' + state);
            const ref = typeof source === 'string' ? all.get(source)?.node : source;
            requireValue(ref && typeof ref === 'object', n.id + ': unknown style reference ' + source);
            calls.set(state, boxStyle(ref, warn));
            if (ref.hasChildren || ref.children?.length) warn('Only the variant box is mapped for ' + state);
        }
        const normal = calls.get('default') ?? 'ideX::ui::BoxStyle{}';
        body.push(`    ${name}->style = ${normal};`, `    ${name}->onUpdate = [control = ${name}](float) {`);
        const rules = { disabled: '!control->IsEnabled()', pressed: 'control->IsPressed()',
            focus: 'control->IsFocusVisible()', hover: 'control->IsHovered()' };
        for (const [state, condition] of Object.entries(rules)) {
            if (calls.has(state))
                body.push(`        if (${condition}) { control->style = ${calls.get(state)}; return; }`);
        }
        body.push(`        control->style = ${normal};`, '    };');
    }

    function emit(n, parent, target, row, slot = 0) {
        const id = n.id;
        const warn = msg => diagnostic(id, msg);
        const box = readBox(n, parent);
        const base = n.type === 'INSTANCE' && defaults.get(n.componentId);
        if (base) usedDefaults.add(n.componentId);
        const tag = taggedControl(n);
        const c = base || tag || controls.has(id) ? { ...tag, ...base, ...controls.get(id) } : undefined;
        const text = n.type === 'TEXT' && !c;
        const children = visible(n.children);
        const branch = !c && !text && children.length;
        const compact = compactRows.includes(id);
        requireValue(!compact || branch, id + ': compactRows requires a container');
        const skin = skinFor(n, box, branch);
        if (skin) {
            const artwork = ['RECTANGLE', 'VECTOR', 'ELLIPSE', 'STAR', 'LINE', 'BOOLEAN_OPERATION', 'REGULAR_POLYGON'];
            requireValue(branch || (!children.length && (c ? c.type === 'Button' && !c.states && n.type === 'TEXT' :
                artwork.includes(n.type))),
                id + ': skin requires a corner tile, leaf artwork or plain button');
            requireValue(!c || (c.text && c.text === n.characters), id + ': skin caption differs from source');
        }
        // Share flat settings rows only when all generated layout and paint operations match.
        // Parameterize data while emitting it. Never rewrite user strings in generated code.
        const rowRoot = branch && n.layoutMode === 'HORIZONTAL' && children.length <= 6 &&
            children.every(child => !visible(child.children).length);
        if (rowRoot) row = { params: [], args: [] };
        const parameter = (kind, value, type = 'const char*') => {
            if (!row) return value;
            const key = kind + (rowRoot ? 0 : slot);
            row.params.push(type + ' ' + key);
            row.args.push(value);
            return key;
        };
        const name = row ? (rowRoot ? 'row' : 'item' + slot) :
            'node_' + identifier(n.name ?? n.id).slice(0, 48).replace(/_$/, '') + '_' + emitted.size;
        const body = branch ? [] : target;
        if (branch) body.push('    using namespace ideX;', '    using namespace ideX::ui;');
        const set = stmt => body.push(`    ${name}->${stmt};`);
        const img = images.get(id) ?? images.get(visible(n.fills).find(p => p.type === 'IMAGE')?.imageRef);
        requireValue(!skin || !img, id + ': cannot combine an image mapping with a skin');
        const svg = !skin && !c && !text && !img && ['VECTOR', 'ELLIPSE', 'STAR', 'LINE', 'BOOLEAN_OPERATION', 'REGULAR_POLYGON'].includes(n.type)
            ? vector(n, box, warn) : undefined;
        let add = 'Add<Widget>()';
        if (c) {
            requireValue(c.enabled === undefined || typeof c.enabled === 'boolean', id + ': enabled must be boolean');
            add = skin ? `Add<CaptionButton>(${str(c.text)}, ${skin})` : control(c, parameter);
            mapped.set(id, c);
            controls.delete(id);
        } else if (text) add = `Add<Label>(${parameter('text', str(characters(n, warn)))})`;
        else if (branch && (skin || compact)) add = `Add<FrameBox>(${skin ?? ""})`;
        else if (skin) add = `Add<Image>(${skin}, Image::Fit::Stretch)`;
        else if (img) add = `Add<Image>(${str(img)}, Image::Fit::Cover)`;
        else if (svg) {
            const literal = svg.match(/[\s\S]{1,8000}/g).map(str).join('\n        ');
            add = `Add<SvgIcon>(SvgImage::FromMemory(${literal}))`;
        }
        emitted.add(id);
        const owner = branch ? 'parent' : parent?.name ?? 'parent';
        body.push(`    auto* ${name} = ${owner}->${add};`);
        set('id = ' + parameter('id', str(id)));
        layout(n, box, parent, set);
        if (compact) set('compact = true');
        if (skin && c && n.style?.fontSize) set('fontSize = ' + f(n.style.fontSize));
        const rect = [box.x - origin.x, box.y - origin.y, box.width, box.height];
        expected.push(`    {${str(id)}, {${rect.map(f).join(', ')}}},`);
        if (!skin && n.opacity != null && n.opacity !== 1) set('opacity = ' + f(n.opacity));
        if (n.rotation || n.isMask || n.itemReverseZIndex || (n.blendMode && !['NORMAL', 'PASS_THROUGH'].includes(n.blendMode)))
            warn('Review transform, mask, stacking or blend mode');
        if (n.strokesIncludedInLayout || n.strokeDashes?.length || n.individualStrokeWeights)
            warn('Review layout and stroke metrics');
        if (c) {
            if (c.accessibleName) set('accessibleName = ' + parameter('accessibleName', str(c.accessibleName)));
            else if (!c.text || ['Slider', 'TextBox', 'ComboBox'].includes(c.type))
                warn('Supply accessibleName for this control');
            if (c.enabled === false) set('enabled = false');
            if (c.type === 'Slider' && c.step != null) {
                requireValue(num(c.step) >= 0, 'Negative slider step');
                set('step = ' + f(c.step));
            }
            addStates(n, c, body, name, warn);
        } else if (text) {
            label(n, set, warn, fonts);
            labels.push(id);
        } else {
            const supported = ['FRAME', 'COMPONENT', 'COMPONENT_SET', 'GROUP', 'INSTANCE', 'RECTANGLE', 'SECTION'].includes(n.type);
            if (skin) {
                if (branch) set('style = ' + boxStyle(n, warn));
            } else if (svg) {
                set('tint = false');
                if (visible(n.effects).length) warn('Effects on SVG paths require review');
            } else if (img) {
                if (n.cornerRadius) set('radius = ' + f(n.cornerRadius));
                warn('Review mapped raster crop and effects');
            } else if (!supported) {
                missing.add(id);
                diagnostic(id, n.type + ' kept as an empty box. Supply an asset or geometry=paths', 'missing');
            } else {
                const paint = boxStyle(n, warn);
                if (!paint.endsWith('{}')) set('style = ' + paint);
                if (visible(n.fills).some(p => p.type === 'IMAGE')) missing.add(id);
            }
            if (n.type === 'INSTANCE' || n.type === 'COMPONENT' || n.interactions?.length || n.reactions?.length ||
                /^(button|checkbox|toggle|slider|switch|input|combobox)\b/i.test(n.name ?? ''))
                warn('Review unmapped component or interaction');
            // Background frames, groups and artwork should never steal a sibling control's click.
            set('hitTestVisible = false');
            const childParent = { ...container(n, box, set, warn), name };
            children.forEach((child, i) => emit(child, childParent, body, row, i + 1));
        }
        if (branch) {
            body.push(`    return ${name};`, '}');
            const params = ['ideX::ui::Widget* parent', ...(row?.params ?? [])].join(', ');
            const args = [parent?.name ?? 'parent', ...(row?.args ?? [])].join(', ');
            const code = body.join('\n');
            const key = params + '\n' + code;
            let builder = row && rows.get(key);
            if (!builder) {
                builder = row ? 'BuildRow_' + identifier(n.name ?? n.id) + '_' + rows.size : 'Build_' + name;
                functions.push(`inline ideX::ui::Widget* ${builder}(${params}) {\n${code}`);
                if (row) rows.set(key, builder);
            }
            target.push(`    ${parent ? '' : 'return '}${builder}(${args});`);
        } else if (!parent) target.push(`    return ${name};`);
    }

    const main = ['inline ideX::ui::Widget* Build(ideX::ui::Widget* parent) {',
                  '    using namespace ideX;', '    using namespace ideX::ui;'];
    emit(root, null, main);
    main.push('}');
    requireValue(!controls.size, 'Unused control IDs: ' + [...controls.keys()].join(', '));
    for (const id of compactRows) requireValue(emitted.has(id), 'Unused compact row ID: ' + id);
    for (const id of skins.keys()) requireValue(emitted.has(id), 'Unused skin ID: ' + id);
    // Audit the original visible tree independently of code emission.
    for (const [id, item] of all) {
        if (emitted.has(id)) continue;
        const owner = mapped.has(item.parent) ? item.parent : replaced.get(item.parent);
        if (owner) replaced.set(id, owner);
        else {
            missing.add(id);
            diagnostic(id, 'Visible node not emitted', 'missing');
        }
    }
    const unused = [...defaults.keys()].filter(id => !usedDefaults.has(id));
    for (const id of unused) diagnostic(id, 'Unused componentId in controlDefaults', 'unused');
    const report = { source: all.size, retained: emitted.size, skins: [...skins.keys()], compactRows, replacements: Object.fromEntries(replaced),
        missing: [...missing], mapped: Object.fromEntries([...mapped].map(([id, c]) => [id, c.type])),
        matchedDefaults: [...usedDefaults], unusedDefaults: unused, issues };

    const styleFns = [...styles].map(([body, name]) => `inline ideX::ui::BoxStyle ${name}() {
    using namespace ideX;
    ui::BoxStyle box;
${body}
    return box;
}`);
    const test = input.preview ?? library.preview ?? {};
    const transparent = test.transparent ?? false;
    requireValue(typeof transparent === 'boolean', 'Expected preview.transparent boolean');
    const navigation = test.navigation ?? [];
    requireValue(Array.isArray(navigation) && navigation.every(id => mapped.get(id)?.type === 'Button') &&
        new Set(navigation).size === navigation.length, 'Expected distinct navigation button IDs');
    const steps = (test.actions ?? []).map(action => {
        requireValue(emitted.has(action.id), 'Unknown action ID ' + action.id);
        if (action.op === 'expectClicks')
            requireValue(mapped.get(action.id)?.type === 'Button' && Number.isSafeInteger(action.value) &&
                action.value >= 0, 'Expected a button ID and nonnegative click count');
        const op = choice({ click: 'Click', enter: 'Enter', space: 'Space', expect: 'Expect', hover: 'Hover',
                            press: 'Press', release: 'Release', focus: 'Focus', expectClicks: 'ExpectClicks' }, action.op);
        const value = action.value ?? '';
        requireValue(['boolean', 'number', 'string'].includes(typeof value), 'Invalid action value');
        return `    {Op::${op}, ${str(action.id)}, ${str(String(value))}},`;
    });
    for (const [id, c] of mapped) {
        if (c.readout != null) {
            requireValue(c.type === 'Slider' && labels.includes(c.readout), 'Invalid slider readout ' + id);
            bindings.push(`    {${str(id)}, ${str(c.readout)}, ${str(c.suffix ?? '')}},`);
        }
        if (c.reset != null) {
            requireValue(c.type === 'Button' && Array.isArray(c.reset), 'Expected button reset array');
            for (const target of c.reset) {
                requireValue(mapped.has(target) && mapped.get(target).type !== 'Button', 'Unknown reset target ' + target);
                bindings.push(`    {${str(id)}, ${str(target)}, ""},`);
            }
        }
    }
    const theme = [];
    for (const key of ['accent', 'track', 'background', 'text']) {
        const hex = test.theme?.[key];
        if (hex === undefined) continue;
        requireValue(typeof hex === 'string' && /^[0-9a-f]{6}$/i.test(hex), 'Expected RGB hex color');
        const col = `ideX::Color::Hex(0x${hex}u)`;
        theme.push(key === 'accent' ? `    theme.SetAccent(${col});` : `    theme.${key} = ${col};`);
    }
    if (test.theme?.radius != null) theme.push('    theme.radius = ' + f(test.theme.radius) + ';');
    // Hash emitted code rather than the REST envelope or canvas origin.
    const signature = [assets, styleFns, functions, main, expected, steps, bindings, theme,
        all.size, replaced.size, missing.size, issues.length];
    if (widgets || transparent || navigation.length) signature.push(widgets, transparent, navigation);
    const hash = createHash('sha256').update(JSON.stringify(signature)).digest('hex').slice(0, 16);
    const namespace = 'Screen_' + identifier(root.name ?? root.id).slice(0, 50).replace(/_$/, '') + '_' + hash;
    report.namespace = namespace;
    const header = `// Generated by tools/figma/convert.mjs. Screen: ideXFrames::${namespace}
#pragma once
#ifndef IDEX_FIGMA_SCREEN_${namespace}
#define IDEX_FIGMA_SCREEN_${namespace}
#include "ideX/ideX.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ideXFrames::${namespace} {
inline constexpr ideX::Vec2 size{${f(origin.width)}, ${f(origin.height)}};
struct Placement { const char* id; ideX::Rect rect; };
inline constexpr Placement expected[] = {
${expected.join('\n')}
};

${[...assets, ...(widgets ? [widgets] : []), ...styleFns, ...functions, main.join('\n')].join('\n\n')}

// Preview-only metadata. Build never installs application actions.
inline constexpr size_t sourceCount = ${all.size}, replacedCount = ${replaced.size};
inline constexpr size_t missingCount = ${missing.size}, issueCount = ${issues.length};
inline constexpr bool transparent = ${transparent};
inline constexpr std::array<const char*, ${navigation.length}> navigation{{${navigation.map(str).join(', ')}}};
enum class Op { Click, Enter, Space, Expect, Hover, Press, Release, Focus, ExpectClicks };
struct Step { Op op; const char* id; const char* value; };
inline constexpr std::array<Step, ${steps.length}> steps{{
${steps.join('\n')}
}};
struct Binding { const char* id; const char* target; const char* suffix; };
inline constexpr std::array<Binding, ${bindings.length}> bindings{{
${bindings.join('\n')}
}};
inline void Configure([[maybe_unused]] ideX::ui::Theme& theme) {
${theme.join('\n')}
}
inline bool FontsAvailable() {
    return ${[...fonts.values()].map(fn => 'bool(' + fn + '())').join(' && ') || 'true'};
}
inline bool SkinsAvailable() {
    return ${textures.map(fn => 'bool(' + fn + '())').join(' && ') || 'true'};
}
} // namespace ideXFrames::${namespace}

// Convenience alias for a single screen. Use the named namespaces for multiple headers.
#ifndef IDEX_FIGMA_DEFAULT_SCREEN
#define IDEX_FIGMA_DEFAULT_SCREEN
namespace figma_ui = ideXFrames::${namespace};
#endif
#endif
`;
    return { header, warnings, report };
}

function checkPaths(paths) {
    const seen = new Set();
    for (const path of paths) {
        const stat = statSync(path, { throwIfNoEntry: false, bigint: true });
        const key = stat ? `${stat.dev}:${stat.ino}` : process.platform === 'win32' ? resolve(path).toLowerCase() : resolve(path);
        requireValue(!seen.has(key), 'Input and output files must be distinct: ' + path);
        seen.add(key);
    }
}
const read = file => JSON.parse(readFileSync(file, 'utf8').replace(/^\uFEFF/, ''));

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    try {
        const [source, output, ...args] = process.argv.slice(2);
        requireValue(source && output, 'Usage: node tools/figma/convert.mjs frame.json Frame.h [--map rules.json] [--report report.json] [--strict]');
        let mapping, reportFile, strict = false;
        while (args.length) {
            const flag = args.shift();
            if (flag === '--map' && args.length) mapping = args.shift();
            else if (flag === '--report' && args.length) reportFile = args.shift();
            else if (flag === '--strict') strict = true;
            else throw new Error('Invalid option ' + flag);
        }
        checkPaths([source, output, mapping, reportFile].filter(Boolean));
        const library = mapping ? read(mapping) : {};
        const assetPaths = new Set();
        for (const key of ['fonts', 'images']) {
            for (const [id, file] of Object.entries(library[key] ?? {})) {
                const path = resolve(dirname(mapping), file);
                requireValue(statSync(path, { throwIfNoEntry: false })?.isFile(), 'Missing asset for ' + id + ': ' + path);
                library[key][id] = path;
                assetPaths.add(path);
            }
        }
        for (const asset of assetPaths) checkPaths([asset, output, reportFile].filter(Boolean));
        const { header, warnings, report } = convert(read(source), library);
        for (const warning of warnings) console.error('Review:', warning);
        if (reportFile) writeFileSync(reportFile, JSON.stringify(report, null, 2) + '\n');
        if (strict && (report.missing.length || report.issues.some(i => i.severity !== 'unused')))
            throw new Error('Unresolved import diagnostics');
        writeFileSync(output, header);
    } catch (error) {
        console.error('ideX Figma:', error.message);
        process.exitCode = 1;
    }
}
