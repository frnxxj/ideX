// Convert one Figma frame into a retained ideX tree. No network or npm dependencies.
import { readFileSync, writeFileSync } from 'node:fs';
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

function label(n, set, warn) {
    const s = n.style ?? n;
    if (s.fontSize != null) set('fontSize = ' + f(s.fontSize));
    if (s.fontWeight >= 600) set('font = parent->GetTheme().BoldFont()');
    if (s.fontFamily || s.fontWeight || s.italic)
        warn(`Check theme font against ${s.fontFamily ?? 'source'} ${s.fontWeight ?? ''}${s.italic ? ' italic' : ''}`);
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
    if (s.textTruncation === 'ENDING') set('ellipsis = true');
    else if (s.textAutoResize === 'HEIGHT' || s.textAutoResize === 'NONE') set('wrap = true');
    const fills = visible(n.fills);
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
function control(c) {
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
        return `Add<${c.type}>(${text}, ${c.checked})`;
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

export function convert(input) {
    const nodes = input.nodes && Object.values(input.nodes);
    if (nodes) requireValue(nodes.length === 1, 'Select exactly one frame');
    const root = nodes ? nodes[0]?.document : input.document ?? input;
    requireValue(root && root.visible !== false, 'Missing or hidden frame');
    const origin = readBox(root);
    requireValue(origin.width > 0 && origin.height > 0, 'Empty frame');
    const controls = new Map(Object.entries(input.controls ?? {}));
    const defaults = new Map(Object.entries(input.controlDefaults ?? {}));
    const seen = new Set(), body = [], expected = [], warnings = [];

    function visit(n, parent) {
        const id = n.id;
        requireValue(typeof id === 'string' && id && !seen.has(id), 'Missing or duplicate ID: ' + id);
        seen.add(id);
        const box = readBox(n, parent);
        const name = 'w' + seen.size;
        const set = stmt => body.push(`    ${name}->${stmt};`);
        const warn = msg => warnings.push(`${id} (${n.name ?? n.type}): ${msg}`);
        const base = n.type === 'INSTANCE' && defaults.get(n.componentId);
        const c = base ? { ...base, ...controls.get(id) } : controls.get(id);
        const text = n.type === 'TEXT';
        const add = c ? control(c) : text ? `Add<Label>(${str(n.characters)})` : 'Add<Widget>()';
        body.push(`    auto* ${name} = ${parent?.name ?? 'parent'}->${add};`);
        set('id = ' + str(id));
        layout(n, box, parent, set);
        const rect = [box.x - origin.x, box.y - origin.y, box.width, box.height];
        expected.push(`    {${str(id)}, {${rect.map(f).join(', ')}}},`);
        if (n.opacity != null && n.opacity !== 1) set('opacity = ' + f(n.opacity));
        if (n.rotation || n.isMask || n.itemReverseZIndex || (n.blendMode && !['NORMAL', 'PASS_THROUGH'].includes(n.blendMode)))
            warn('Review transform, mask, stacking or blend mode');

        if (c) {
            controls.delete(id);
            if (c.accessibleName) set('accessibleName = ' + str(c.accessibleName));
            else if (!c.text || ['Slider', 'TextBox', 'ComboBox'].includes(c.type))
                warn('Supply accessibleName for this control');
            if (c.enabled === false) set('enabled = false');
            if (c.type === 'Slider' && c.step != null) {
                requireValue(num(c.step) >= 0, 'Negative slider step');
                set('step = ' + f(c.step));
            }
        } else if (text) {
            label(n, set, warn);
        } else {
            const supported = ['FRAME', 'COMPONENT', 'GROUP', 'INSTANCE', 'RECTANGLE', 'SECTION'].includes(n.type);
            if (!supported) warn(`${n.type} kept as an empty box. Replace with SvgIcon, Image or custom drawing`);
            else style(n, set, warn);
            if (n.type === 'INSTANCE' || n.type === 'COMPONENT') warn('Review component behavior and control mapping');
            if (n.type === 'RECTANGLE' || !supported) set('hitTestVisible = false');
            const childParent = { ...container(n, box, set, warn), name };
            if (supported) for (const child of visible(n.children)) visit(child, childParent);
        }
    }
    visit(root);
    requireValue(!controls.size, 'Unused control IDs: ' + [...controls.keys()].join(', '));
    const header = `// Generated by tools/figma/convert.mjs. Keep event handlers outside this file.
#pragma once
#include "ideX/ideX.h"

namespace figma_ui {
inline constexpr ideX::Vec2 size{${f(origin.width)}, ${f(origin.height)}};
struct Placement { const char* id; ideX::Rect rect; };
inline constexpr Placement expected[] = {
${expected.join('\n')}
};

inline ideX::ui::Widget* Build(ideX::ui::Widget* parent) {
    using namespace ideX;
    using namespace ideX::ui;
${body.join('\n')}
    return w1;
}
} // namespace figma_ui
`;
    return { header, warnings };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    try {
        const [source, output] = process.argv.slice(2);
        requireValue(process.argv.length === 4, 'Usage: node tools/figma/convert.mjs frame.json Frame.h');
        const input = JSON.parse(readFileSync(source, 'utf8').replace(/^\uFEFF/, ''));
        const { header, warnings } = convert(input);
        for (const warning of warnings) console.error('Review:', warning);
        writeFileSync(output, header);
    } catch (error) {
        console.error('ideX Figma:', error.message);
        process.exitCode = 1;
    }
}
