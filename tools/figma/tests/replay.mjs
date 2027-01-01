// Preload only in a local figma-mcp-free child. Replay one recorded REST response.
// Any other fetch is an error. Never read or send real credentials in this mode.
import { readFileSync } from 'node:fs';

const json = readFileSync(process.env.IDEX_RECORDED_RESPONSE, 'utf8');
const ids = Object.keys(JSON.parse(json).nodes);
globalThis.fetch = async input => {
    const url = new URL(input);
    if (url.origin !== 'https://api.figma.com' || url.pathname !== '/v1/files/RecordedFrame/nodes' ||
        ids.length !== 1 || url.searchParams.get('ids') !== ids[0])
        throw new Error('Unexpected request during recorded Figma test');
    return new Response(json, { headers: { 'Content-Type': 'application/json' } });
};
