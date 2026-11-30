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
