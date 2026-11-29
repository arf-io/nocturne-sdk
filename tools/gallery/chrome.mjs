// Drive headless Chrome over the DevTools protocol with Node's own
// WebSocket: no packages. CHROME names the browser binary.
import {spawn} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';

const CANDIDATES = ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/google-chrome',
                    '/usr/bin/chromium', '/usr/bin/chromium-browser'];

export function chromePath() {
    const found = [process.env.CHROME, ...CANDIDATES].find(p => p && existsSync(p));
    if (!found) throw new Error('no Chrome found: set CHROME to the browser binary');
    return found;
}

export async function launch({width = 1600, height = 1000, scale = 2} = {}) {
    const profile = mkdtempSync(join(tmpdir(), 'nocturne-chrome-'));
    const child = spawn(chromePath(), ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
                                       '--no-first-run', '--no-default-browser-check', '--hide-scrollbars', '--mute-audio',
                                       `--window-size=${width},${height}`, `--force-device-scale-factor=${scale}`, 'about:blank'],
                        {stdio: ['ignore', 'ignore', 'pipe']});
    const exited = new Promise(resolve => child.once('exit', resolve));
    let stderr = '';
    child.stderr.on('data', d => { stderr += d; });
    const portFile = join(profile, 'DevToolsActivePort');
    for (let i = 0; i < 200 && !existsSync(portFile); i++) await new Promise(r => setTimeout(r, 50));
    if (!existsSync(portFile)) { child.kill(); throw new Error(`Chrome did not start: ${stderr.slice(0, 400)}`); }
    let port, path;
    for (let i = 0; i < 50; i++) {
        [port, path] = readFileSync(portFile, 'utf8').split('\n');
        if (path) break;
        await new Promise(r => setTimeout(r, 50));
    }
    const ws = new WebSocket(`ws://127.0.0.1:${port}${path}`);
    await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = reject; });
    let next = 0;
    const waiting = new Map(), listeners = [];
    ws.onmessage = m => {
        const msg = JSON.parse(m.data);
        if (msg.id !== undefined && waiting.has(msg.id)) {
            const {resolve, reject} = waiting.get(msg.id);
            waiting.delete(msg.id);
            msg.error ? reject(new Error(`${msg.error.message} ${msg.error.data ?? ''}`)) : resolve(msg.result);
        } else for (const l of listeners) l(msg);
    };
    const send = (method, params = {}, sessionId) => new Promise((resolve, reject) => {
        const id = ++next;
        waiting.set(id, {resolve, reject});
        ws.send(JSON.stringify({id, method, params, sessionId}));
    });
    const browser = {
        send,
        async page(url, {width: w = width, height: h = height} = {}) {
            const {targetId} = await send('Target.createTarget', {url: 'about:blank'});
            const {sessionId} = await send('Target.attachToTarget', {targetId, flatten: true});
            const call = (method, params) => send(method, params, sessionId);
            const logs = [];
            listeners.push(msg => {
                if (msg.sessionId !== sessionId) return;
                if (msg.method === 'Runtime.consoleAPICalled') logs.push(`${msg.params.type}: ${msg.params.args.map(a => a.value ?? a.description).join(' ')}`);
                if (msg.method === 'Runtime.exceptionThrown') logs.push(`exception: ${msg.params.exceptionDetails.exception?.description ?? msg.params.exceptionDetails.text}`);
                if (msg.method === 'Network.requestWillBeSent') logs.push(`request: ${msg.params.request.url.slice(0, 120)}`);
            });
            await call('Runtime.enable');
            await call('Page.enable');
            await call('Network.enable');
            await call('Emulation.setDeviceMetricsOverride', {width: w, height: h, deviceScaleFactor: scale, mobile: false});
            const page = {
                logs, call,
                async goto(target) {
                    await call('Page.navigate', {url: target});
                    await page.waitFor('document.body && document.body.dataset.ready', 60000);
                },
                async evaluate(expression) {
                    const r = await call('Runtime.evaluate', {expression, awaitPromise: true, returnByValue: true});
                    if (r.exceptionDetails) throw new Error(`page: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
                    return r.result.value;
                },
                async waitFor(expression, timeout = 20000) {
                    const end = Date.now() + timeout;
                    for (;;) {
                        const v = await page.evaluate(expression).catch(() => undefined);
                        if (v) return v;
                        if (Date.now() > end) throw new Error(`timed out waiting for ${expression}; logs: ${logs.slice(-5).join(' | ')}`);
                        await new Promise(r => setTimeout(r, 50));
                    }
                },
                async screenshot(file, clip) {
                    const r = await call('Page.captureScreenshot', {format: 'png', captureBeyondViewport: false, ...(clip ? {clip: {...clip, scale: 1}} : {})});
                    writeFileSync(file, Buffer.from(r.data, 'base64'));
                },
                async key(type, params) { await call('Input.dispatchKeyEvent', {type, ...params}); },
                async mouse(type, x, y, extra = {}) { await call('Input.dispatchMouseEvent', {type, x, y, button: 'left', clickCount: 1, ...extra}); },
                async insertText(text) { await call('Input.insertText', {text}); },
                close: () => send('Target.closeTarget', {targetId}),
            };
            return page;
        },
        async close() {
            const forceExit = setTimeout(() => child.kill('SIGKILL'), 3000);
            try {
                // Chrome can disconnect before acknowledging Browser.close.
                void send('Browser.close').catch(() => {});
                await exited;
            } finally {
                clearTimeout(forceExit);
                ws.close();
                // Chrome helpers can inherit stderr and hold the pipe after exit.
                child.stderr.destroy();
                rmSync(profile, {recursive: true, force: true, maxRetries: 10, retryDelay: 100});
            }
        },
    };
    return browser;
}
