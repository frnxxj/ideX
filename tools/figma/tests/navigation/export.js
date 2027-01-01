// Figma Plugin API. Append: return await exportNavigation("1:2");
// Only the selected row is read. Temporary paint layers are removed even on error.
async function exportNavigation(frameId) {
    const row = await figma.getNodeByIdAsync(frameId);
    if (row?.type !== 'FRAME' || row.layoutMode !== 'HORIZONTAL' || row.parent?.type !== 'PAGE')
        throw Error('Select a top-level horizontal frame');
    const [logo, ...links] = row.children;
    if (logo?.type !== 'GROUP' || logo.children.length !== 2 ||
        !links.length || links.some(t => t.type !== 'TEXT'))
        throw Error('Expected the logo and text links');
    const [rect, bolt] = logo.children;
    if (rect.type !== 'RECTANGLE' || bolt.type !== 'VECTOR')
        throw Error('Expected a rectangular background and a vector mark');
    for (const link of links) await figma.loadFontAsync(link.fontName);

    function read(node) {
        const out = { id: node.id, type: node.type, name: node.name, absoluteBoundingBox: node.absoluteBoundingBox };
        for (const key of ['visible', 'opacity', 'blendMode', 'fills', 'strokes', 'strokeAlign', 'strokeWeight',
            'cornerRadius', 'cornerSmoothing', 'effects', 'clipsContent', 'layoutMode', 'itemSpacing',
            'paddingTop', 'paddingLeft', 'paddingRight', 'paddingBottom', 'primaryAxisAlignItems',
            'counterAxisAlignItems', 'layoutSizingHorizontal', 'layoutSizingVertical', 'layoutPositioning',
            'strokesIncludedInLayout']) {
            if (key in node) out[key] = node[key];
        }
        if (node.type === 'TEXT') {
            const t = node;
            out.characters = t.characters;
            out.style = {
                fontFamily: t.fontName.family, fontStyle: t.fontName.style, fontWeight: t.fontWeight,
                fontSize: t.fontSize,
                letterSpacing: t.letterSpacing.value * (t.letterSpacing.unit === 'PERCENT' ? t.fontSize / 100 : 1),
                textAlignHorizontal: t.textAlignHorizontal, textAlignVertical: t.textAlignVertical,
                textAutoResize: t.textAutoResize, textCase: t.textCase
            };
            if (t.lineHeight.unit === 'PIXELS') out.style.lineHeightPx = t.lineHeight.value;
        }
        if (node.type === 'VECTOR') out.fillGeometry = node.fillGeometry;
        if ('children' in node) out.children = node.children.map(read);
        return out;
    }

    const frame = { document: read(row) };
    const skins = {}, controls = {}, actions = [];
    const png = async node => figma.base64Encode(await node.exportAsync({
        format: 'PNG', constraint: { type: 'SCALE', value: 1 }, useAbsoluteBounds: true
    }));
    const tile = figma.createFrame();
    try {
        tile.x = row.x + row.width + 100;
        tile.y = row.y;
        const edge = 2 * (Math.ceil(row.cornerRadius + row.strokeWeight) + 1);
        tile.resize(edge, edge);
        tile.fills = row.fills;
        tile.strokes = row.strokes;
        tile.strokeWeight = row.strokeWeight;
        tile.strokeAlign = row.strokeAlign;
        tile.cornerRadius = row.cornerRadius;
        skins[row.id] = { corners: await png(tile) };
    } finally { tile.remove(); }

    // Isolate each leaf with its solid backing to preserve antialias coverage.
    for (const node of [rect, bolt, ...links]) {
        const matte = figma.createFrame();
        try {
            matte.x = row.x + row.width + 100;
            matte.y = row.y;
            matte.resize(node.width, node.height);
            matte.clipsContent = true;
            matte.fills = node === bolt ? rect.fills : row.fills;
            const copy = node.clone();
            try {
                matte.appendChild(copy);
                copy.x = 0;
                copy.y = 0;
                skins[node.id] = await png(matte);
            } finally { copy.remove(); }
        } finally { matte.remove(); }
    }
    for (const { id, characters } of links) {
        controls[id] = { type: 'Button', text: characters };
        actions.push({ id, op: 'click' }, { id, op: 'expectClicks', value: 1 },
            { id, op: 'enter' }, { id, op: 'space' }, { id, op: 'expectClicks', value: 3 });
    }
    const preview = { transparent: true, theme: { accent: '384318', text: '202020' },
        navigation: links.map(t => t.id), actions };
    return { frame, mapping: { skins, controls, compactRows: [row.id], preview } };
}
