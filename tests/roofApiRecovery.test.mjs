import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const nodes = JSON.parse(readFileSync(new URL('../nodered/flows/roof-api.json', import.meta.url), 'utf8'));
const source = nodes.find(n => n.id === 'telemetry-update').func;
const update = new Function('msg', 'flow', source);
function context(telemetry = {}) {
  const values = new Map([
    ['telemetry', { online: '1', open_limit: '0', close_limit: '0', moving: '0', fault: '0', fault_code: '0', ...telemetry }],
    ['last_command', 'close'],
    ['inflight', { action: 'close', targetState: 'CLOSED', res: {} }]
  ]);
  const flow = { get: k => values.get(k), set: (k, v) => values.set(k, v) };
  return { flow, values, send: (topic, payload) => update({ topic: `Observatory/roof-esp/${topic}`, payload }, flow) };
}
test('pending close survives a stopped motor and a closed-limit blip', () => {
  const c = context({ close_pending: '1', close_result: 'pending' });
  assert.equal(c.send('close_limit', '1'), null);
  assert.equal(c.values.get('derived_state'), 'CLOSING');
  assert.ok(c.values.get('inflight'));
});
test('transient BOTH_LIMITS holds the request until confirmed closure', () => {
  const c = context({ close_pending: '1', close_result: 'recovering', fault: '1', fault_code: 'BOTH_LIMITS' });
  assert.equal(c.send('close_limit', '1'), null);
  assert.equal(c.send('fault', '0'), null);
  assert.equal(c.send('fault_code', '0'), null);
  assert.equal(c.send('close_pending', '0'), null);
  assert.equal(c.values.get('derived_state'), 'UNKNOWN');
  assert.equal(c.send('close_result', 'closed').payload.ok, true);
  assert.equal(c.values.get('inflight'), null);
});
test('retry exhaustion and timeout faults return a failure promptly', () => {
  for (const code of ['TIMEOUT_OPEN', 'TIMEOUT_CLOSE', 'CLOSE_RECOVERY_EXHAUSTED', 'LIMITS_UNKNOWN']) {
    const c = context({ fault: '1', close_pending: '0', close_result: 'failed' });
    const reply = c.send('fault_code', code);
    assert.equal(reply.payload.ok, false);
    assert.match(reply.payload.message, new RegExp(code));
    assert.equal(c.values.get('inflight'), null);
  }
});
test('legacy firmware retains completion from raw limits', () => {
  const c = context();
  assert.equal(c.send('close_limit', '1').payload.ok, true);
});
test('flow subscribes to the firmware completion topics', () => {
  for (const suffix of ['close_pending', 'close_result']) {
    assert.ok(nodes.some(n => n.type === 'mqtt in' && n.topic === `Observatory/roof-esp/${suffix}`));
  }
});
