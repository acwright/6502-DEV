// Headless Chrome on one page, driven over its DevTools protocol: for the
// page's own test (page.mjs) and the stability check's browsers.
//
//   const tab = await openChrome(profileFolder)
//   await tab.cdp('Page.navigate', { url })
//   await tab.until(`document.title === 'DB Controller'`)
//   tab.problems   script errors and console errors and warnings, as seen
//   tab.statuses   the HTTP status of each load of the page, as it came over the
//                  wire: a copy revalidated is 304 here (the protocol's own
//                  response event says 200 for it, the cached copy's)
//   tab.close()
//
// CHROME names the browser; Google Chrome unless set.
import { spawn } from 'node:child_process'
import { existsSync, readFileSync } from 'node:fs'
import { join } from 'node:path'

export const CHROME = process.env.CHROME ?? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))

export async function openChrome(profile) {
  const browser = spawn(CHROME, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run',
    '--no-default-browser-check', '--window-size=1440,1100', 'about:blank'], { stdio: 'ignore' })
  let debugPort = null
  for (let i = 0; i < 100 && !debugPort; i++) {
    await sleep(100)
    const file = join(profile, 'DevToolsActivePort')
    if (existsSync(file)) debugPort = readFileSync(file, 'utf8').split('\n')[0]
  }
  if (!debugPort) throw new Error('Chrome never opened its DevTools port')
  const targets = await (await fetch(`http://127.0.0.1:${debugPort}/json/list`)).json()
  const socket = new WebSocket(targets.find((t) => t.type === 'page').webSocketDebuggerUrl)
  await new Promise((r) => socket.addEventListener('open', r))

  let nextId = 1
  const pending = new Map(), problems = [], statuses = [], documents = new Set()
  socket.addEventListener('message', (event) => {
    const m = JSON.parse(event.data)
    if (m.id && pending.has(m.id)) {
      pending.get(m.id)(m)
      pending.delete(m.id)
    } else if (m.method === 'Runtime.exceptionThrown') {
      problems.push(`exception: ${m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text}`)
    } else if (m.method === 'Runtime.consoleAPICalled' && ['error', 'warning'].includes(m.params.type)) {
      problems.push(`console ${m.params.type}: ${m.params.args.map((a) => a.value ?? a.description).join(' ')}`)
    } else if (m.method === 'Network.requestWillBeSent' && m.params.type === 'Document') {
      documents.add(m.params.requestId)
    } else if (m.method === 'Network.responseReceivedExtraInfo' && documents.has(m.params.requestId)) {
      statuses.push(m.params.statusCode)
    } else if (m.method === 'Log.entryAdded' && m.params.entry.level === 'error') {
      problems.push(`log: ${m.params.entry.text} ${m.params.entry.url ?? ''}`)
    }
  })
  const cdp = (method, params = {}) => new Promise((resolveIt, reject) => {
    const id = nextId++
    pending.set(id, (m) => (m.error ? reject(new Error(`${method}: ${m.error.message}`)) : resolveIt(m.result)))
    socket.send(JSON.stringify({ id, method, params }))
  })
  const js = async (expression) => {
    const r = await cdp('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })
    if (r.exceptionDetails) throw new Error(`${expression}: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`)
    return r.result.value
  }
  // Waits until the expression is true in the page (an error counts as not
  // yet); false after `ms`.
  const until = async (expression, ms = 5000) => {
    const t = Date.now()
    while (Date.now() - t < ms) {
      if (await js(`(() => { try { return !!(${expression}) } catch { return false } })()`)) return true
      await sleep(50)
    }
    return false
  }
  await cdp('Runtime.enable')
  await cdp('Page.enable')
  await cdp('Network.enable')
  await cdp('Log.enable')
  return {
    cdp, js, until, problems, statuses,
    text: (id) => js(`document.getElementById(${JSON.stringify(id)}).textContent`),
    click: (selector) => js(`document.querySelector(${JSON.stringify(selector)}).click()`),
    close() { socket.close(); browser.kill() },
  }
}
