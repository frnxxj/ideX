// Standalone Figma development plugin entry point. Copy to a new plugin's code.js.
// The frame is sent only to this plugin's UI. No external requests or canvas edits.
// Keep sibling variant box styles separate from the selected frame's layout tree.
async function componentVariants(node) {
    const result = {};
    const instances = node.findAllWithCriteria ? node.findAllWithCriteria({ types: ['INSTANCE'] }) : [];
    if (node.type === 'INSTANCE') instances.unshift(node);
    for (const instance of instances) {
        try {
            const component = await instance.getMainComponentAsync();
            const family = component && component.parent;
            if (!family || family.type !== 'COMPONENT_SET' || result[family.id]) continue;
            const exported = await family.exportAsync({ format: 'JSON_REST_V1' });
            result[family.id] = exported.document.children.map(child => {
                const box = { hasChildren: !!(child.children && child.children.length) };
                for (const key of ['id', 'name', 'visible', 'fills', 'strokes', 'strokeWeight',
                                   'strokeAlign', 'cornerRadius', 'rectangleCornerRadii', 'effects'])
                    box[key] = child[key];
                return box;
            });
        } catch (error) {
            figma.notify('Check variants of ' + instance.id + ' manually.');
        }
    }
    return result;
}

async function exportFrame() {
    const selection = figma.currentPage.selection;
    if (selection.length !== 1) {
        figma.closePlugin('Select one frame or component.');
        return;
    }
    const node = selection[0];
    const result = await node.exportAsync({ format: 'JSON_REST_V1' });
    if (!result.document) throw new Error('No document in frame export');
    const variants = await componentVariants(node);
    figma.showUI(`<!doctype html>
        <style>
            body { font: 13px system-ui; margin: 18px; color: #242733 }
            strong { display: block; overflow: hidden; white-space: nowrap; text-overflow: ellipsis }
            a { display: inline-block; background: #204e48; color: white; margin: 12px 6px 0 0;
                padding: 8px 12px; border-radius: 6px; text-decoration: none }
        </style>
        <strong id="name"></strong>
        <div id="files"></div>
        <script>
            window.onmessage = event => {
                const m = event.data.pluginMessage;
                if (!m) return;
                document.getElementById('name').textContent = m.name;
                const link = document.createElement('a');
                link.download = m.filename;
                link.textContent = m.filename;
                link.href = URL.createObjectURL(new Blob([m.data], {type:m.mime}));
                document.getElementById('files').appendChild(link);
            };
        </script>`, { width: 310, height: 110, title: 'Export for ideX' });
    figma.ui.postMessage({
        name: node.name, filename: 'frame.json', mime: 'application/json',
        data: JSON.stringify({ document: result.document, componentVariants: variants }, null, 2)
    });
    try {
        const png = await node.exportAsync({ format: 'PNG', constraint: { type: 'SCALE', value: 1 }, useAbsoluteBounds: true });
        figma.ui.postMessage({ name: node.name, filename: 'frame.png', mime: 'image/png', data: png });
    } catch (error) {
        figma.notify('PNG unavailable. JSON is ready. ' + error.message);
    }
}

exportFrame().catch(error => figma.closePlugin('Export failed. ' + error.message));
