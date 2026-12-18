// A program run beside the page: an application in a thread of its own, which sends back only the cells that changed.
//
// As a worker it is asked by message and answers by message. Where a page has no module workers, player(post) runs the
// same thing in the page.
//   {start: {module, args, env}}                           answers {ready: true}
//   {tick: {timeUs, columns, rows, reduced}}           answers {change} with what App.change gave: null for no change
//   {failed: text}                                     instead of either, and then nothing more
import {App} from './host.mjs?v=4b8704cdcb09';

export function player(post) {
    let app = null, failed = false, before = Promise.resolve();
    const act = async ({start, tick}) => {
        if (start) {
            app = await App.start(start.module, {args: start.args, env: start.env, log: (fd, line) => console.debug(`[${start.args[0]}] ${line}`)});
            post({ready: true});
        } else if (tick && app) {
            app.reduced = tick.reduced;
            const change = app.change(tick.timeUs, tick.columns, tick.rows);
            post({change}, change ? [change.words.buffer, change.runs.buffer] : []);
        }
    };
    // One after another: a tick that arrives while the program starts waits for it.
    return message => {
        before = before.then(() => (failed ? null : act(message))).catch(error => { failed = true; post({failed: String(error?.message ?? error)}); });
        return before;
    };
}

if (typeof WorkerGlobalScope !== 'undefined' && globalThis instanceof WorkerGlobalScope) {
    const take = player((message, transfer) => globalThis.postMessage(message, transfer));
    globalThis.addEventListener('message', event => take(event.data));
}
