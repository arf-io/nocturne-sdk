// The pages ask for the script and the stylesheet by a hash of their content.
import test from 'node:test';
import assert from 'node:assert/strict';
import {appPage, notFound, setAssetVersions} from '../pages.mjs';

test('a page names its script and stylesheet by the versions the build gives', () => {
    setAssetVersions({script: 'abc123', css: 'def456'});
    const studio = appPage('studio', {});
    assert.match(studio, /js\/site\.mjs\?v=abc123"/);
    assert.match(studio, /site\.css\?v=def456"/);
    assert.match(notFound(), /site\.css\?v=def456"/);
    setAssetVersions({script: 'zzz999', css: 'def456'});
    assert.match(appPage('studio', {}), /js\/site\.mjs\?v=zzz999"/);
    setAssetVersions();
    assert.match(appPage('studio', {}), /js\/site\.mjs"/);
    assert.match(notFound(), /site\.css"/);
});

test('only the Studio page may reach the font host; every other page reaches the site alone', () => {
    const policy = html => /http-equiv="Content-Security-Policy" content="([^"]*)"/.exec(html)[1];
    const connect = html => /connect-src ([^;]*)/.exec(policy(html))[1];
    assert.equal(connect(appPage('studio', {})), "'self' https://raw.githubusercontent.com");
    assert.equal(connect(appPage('gallery', {exhibits: []})), "'self'");
    assert.equal(connect(notFound()), "'self'");
    // Nothing else in any policy names a host.
    for (const html of [appPage('studio', {}), appPage('gallery', {exhibits: []}), notFound()])
        assert.equal(policy(html).replace('https://raw.githubusercontent.com', '').includes('http'), false);
});
