// Optional Win32/DX11 integration test. The supplied local server provides its own MCP SDK.
import { createRequire } from 'node:module';
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { join, resolve } from 'node:path';

const root = fileURLToPath(new URL('../../', import.meta.url));
const [mode, entry, source, target, mapping] = process.argv.slice(2);

async function getFrame(server, fileId, nodeId, env, preloads) {
    const sdk = createRequire(server);
    const { Client } = sdk('@modelcontextprotocol/sdk/client/index.js');
    const { StdioClientTransport } = sdk('@modelcontextprotocol/sdk/client/stdio.js');
    const client = new Client({ name: 'idex-figma-test', version: '1' });
    const transport = new StdioClientTransport({ command: process.execPath, args: [...preloads, server], env });
    try {
        await client.connect(transport);
        const result = await client.callTool({ name: 'get_nodes', arguments: { fileId, nodeIds: [nodeId] } });
        if (result.isError) throw new Error('MCP get_nodes failed. Check node access and server configuration.');
        const data = JSON.parse(result.content.find(item => item.type === 'text').text);
        const node = data.nodes?.[nodeId];
        if ((node?.document ?? node)?.id !== nodeId) throw new Error('Unexpected or missing node in MCP result');
        return { nodes: { [nodeId]: node } };
    } finally {
        await client.close();
    }
}

async function getReference(file, id) {
    const url = new URL('https://api.figma.com/v1/images/' + encodeURIComponent(file));
    url.search = new URLSearchParams({ ids: id, format: 'png', scale: '1', use_absolute_bounds: 'true' });
    const result = await fetch(url, {
        headers: { 'X-Figma-Token': process.env.FIGMA_TOKEN }, redirect: 'error', signal: AbortSignal.timeout(60000)
    });
    if (!result.ok) throw new Error('Figma images API HTTP ' + result.status);
    const image = new URL((await result.json()).images[id]);
    if (image.protocol !== 'https:') throw new Error('Expected HTTPS image');
    const png = await fetch(image, { redirect: 'error', signal: AbortSignal.timeout(60000) });
    if (!png.ok) throw new Error('Image fetch HTTP ' + png.status);
    return Buffer.from(await png.arrayBuffer());
}

function run(cmd, ...args) {
    const result = spawnSync(cmd, args, { stdio: 'inherit', windowsHide: true });
    if (result.error) throw result.error;
    if (result.status !== 0) throw new Error(`${args[0]} failed (exit ${result.status})`);
}

async function main() {
    if (!['--live', '--replay'].includes(mode) || !target)
        throw new Error('Use --live server.js FILE_KEY NODE_ID [map.json] or --replay server.js rest.json ref.png [map.json]');
    const live = mode === '--live';
    if (live && !process.env.FIGMA_TOKEN) throw new Error('Live test requires FIGMA_TOKEN');
    const file = live ? source : 'RecordedFrame';
    const id = live ? target : Object.keys(JSON.parse(readFileSync(source, 'utf8')).nodes)[0];
    const env = live ? { FIGMA_TOKEN: process.env.FIGMA_TOKEN }
                     : { FIGMA_TOKEN: 'offline', IDEX_RECORDED_RESPONSE: resolve(source) };
    const preloads = live ? [] : ['--import', new URL('tests/replay.mjs', import.meta.url).href];
    const frame = await getFrame(resolve(entry), file, id, env, preloads);
    const png = live ? await getReference(file, id) : readFileSync(target);
    if (png.toString('hex', 0, 8) !== '89504e470d0a1a0a') throw new Error('Invalid PNG');
    mkdirSync('build', { recursive: true });
    const out = mkdtempSync(resolve('build', 'figma-'));
    console.log(live ? 'Live Figma via MCP' : 'Recorded REST response via MCP', id, out);
    const json = join(out, 'source.json'), ref = join(out, 'reference.png'), render = join(out, 'actual.png');
    writeFileSync(json, JSON.stringify(frame));
    writeFileSync(ref, png);
    const map = mapping ? ['-DIDEX_FIGMA_MAP=' + resolve(mapping)] : [];
    run('cmake', '-S', root, '-B', out, '-A', 'x64', '-DIDEX_BUILD_TESTS=OFF', '-DIDEX_BUILD_EXAMPLES=OFF',
        '-DIDEX_FIGMA_INPUT=' + json, ...map);
    run('cmake', '--build', out, '--config', 'Release', '--target', 'ideX_figma', '--parallel', '4');
    const exe = join(out, 'tools', 'figma', 'Release', 'ideX_figma.exe');
    run(exe, '--check');
    run(exe, '--screenshot', render);
    run(exe, '--compare', ref, render);
}

main().catch(error => {
    console.error('Figma integration:', error.message);
    process.exitCode = 1;
});
