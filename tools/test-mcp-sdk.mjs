// Test-only token belongs to the native emulator, never to a physical device.
import assert from 'node:assert/strict';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const root = join(process.env.MCP_SDK_DIR, 'node_modules/@modelcontextprotocol/sdk/dist/esm');
const { Client } = await import(pathToFileURL(join(root, 'client/index.js')).href);
const { StreamableHTTPClientTransport } = await import(pathToFileURL(join(root, 'client/streamableHttp.js')).href);
const url = new URL(process.env.MCP_TEST_URL);
const headers = { Authorization: `Bearer ${'a'.repeat(64)}` };
const client = new Client({ name: 'kubik-native-sdk-test', version: '1' });
const transport = new StreamableHTTPClientTransport(url, { requestInit: { headers } });
await client.connect(transport);
try {
    const listing = await client.listTools();
    assert.equal(listing.tools.length, 18);
    assert(listing.tools.some(tool => tool.name === 'kubik_animate'));
    const status = await client.callTool({ name: 'kubik_get_status', arguments: {} });
    assert.equal(JSON.parse(status.content[0].text).device, 'kubik-native');
    const animation = await client.callTool({ name: 'kubik_animate', arguments: { id: 'sdk-test', emotion: 'happy' } });
    assert.equal(animation.isError, false);
    assert.equal(JSON.parse(animation.content[0].text).status, 'queued');
    await assert.rejects(client.callTool({ name: 'kubik_animate', arguments: { id: 'bad', emotion: 42 } }));
    async function call(name, args = {}) {
        const result = await client.callTool({ name, arguments: args });
        assert.equal(result.isError, false);
        return JSON.parse(result.content[0].text);
    }
    assert.equal((await call('kubik_speak', { text: 'Привет!', emotion: 'joy' })).queued, true);
    const msg = await call('kubik_next_message');
    assert.equal(msg.text, 'Проверка');
    assert.equal(msg.type, 'voice_input');
    const wrong = await client.callTool({ name: 'kubik_ack_message', arguments: { id: 'wrong' } });
    assert.equal(wrong.isError, true);
    assert.deepEqual(await call('kubik_next_message'), msg);
    assert.equal((await call('kubik_ack_message', { id: msg.id })).acknowledged, true);
    assert.equal((await call('kubik_next_message')).message, null);
    const cancel = await client.callTool({ name: 'kubik_cancel', arguments: { id: 'sdk-test' } });
    assert.equal(cancel.isError, false);
    assert.equal((await fetch(url, { method: 'GET', headers })).status, 405);
    assert.equal((await fetch(url, { method: 'GET', headers: { Authorization: 'Bearer invalid' } })).status, 401);
    const denied = await fetch(url, { method: 'GET', headers: { ...headers, Origin: 'https://example.invalid' } });
    assert.equal(denied.status, 403);
    console.log('Official MCP TypeScript SDK 1.25.3: initialize, list, status, animate, speak, transcript, ACK, invalid args, cancel passed');
} finally {
    await client.close();
}
