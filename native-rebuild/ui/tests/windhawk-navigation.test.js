import test from 'node:test';
import assert from 'node:assert/strict';
import {
  windhawkDetailOrigin,
  windhawkReturnPage,
  windhawkDetailPage,
} from '../windhawk.js';

test('module details remember whether they were opened from home, store or the installed list', () => {
  assert.equal(windhawkDetailOrigin('home', 'list'), 'home');
  assert.equal(windhawkDetailOrigin('windhawk', 'store'), 'store');
  assert.equal(windhawkDetailOrigin('windhawk', 'list'), 'list');
  assert.equal(windhawkReturnPage('home'), 'list');
  assert.equal(windhawkReturnPage('store'), 'store');
  assert.equal(windhawkReturnPage('list'), 'list');
});

test('detail page labels the back button for its origin', () => {
  assert.match(windhawkDetailPage({detailOrigin: 'home', detailStatus: 'loading'}), /返回首页/);
  assert.match(windhawkDetailPage({detailOrigin: 'store', detailStatus: 'loading'}), /返回模块商城/);
  assert.match(windhawkDetailPage({detailOrigin: 'list', detailStatus: 'loading'}), /返回模块列表/);
});

test('an uninstalled store mod exposes Install instead of installed-only controls', () => {
  const html = windhawkDetailPage({
    detailOrigin: 'store',
    detailStatus: 'ready',
    detail: {
      id: 'accent-color-sync',
      metadata: { name: 'Accent Color Sync', description: 'Sync accent color', version: '1.6' },
      readme: 'Repository readme',
      degraded: true,
    },
    installed: new Map(),
    storeMods: new Map(),
    schema: [],
    config: {},
    pending: 0,
  });
  assert.match(html, /data-wh-install="accent-color-sync"/);
  assert.match(html, /尚未安装/);
  assert.doesNotMatch(html, /data-wh-toggle=/);
  assert.doesNotMatch(html, /data-wh-localize=/);
});
