/* Optional visual QA via an isolated Chromium/Edge DevTools instance. Node >=22. */
const assert = require("node:assert/strict");
const fs = require("node:fs/promises");
const path = require("node:path");
const [artifacts, downloads, debug = "http://127.0.0.1:9333"] = process.argv.slice(2);
const browserOrigin = "http://127.0.0.1:8765";
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

async function main() {
  const downloadDirectory = await fs.mkdtemp(path.join(downloads, "run-"));
  const target = await fetch(debug + "/json/new?about:blank", {method: "PUT"}).then(r => r.json());
  const connection = new WebSocket(target.webSocketDebuggerUrl);
  const responses = new Map(), exceptions = [], requested = [];
  let sequence = 0;
  connection.addEventListener("message", ({data}) => {
    const message = JSON.parse(data);
    if (message.method === "Runtime.exceptionThrown") exceptions.push(message.params.exceptionDetails.text);
    if (message.method === "Network.requestWillBeSent") requested.push(message.params.request.url);
    const callback = responses.get(message.id);
    if (callback) {
      responses.delete(message.id);
      if (message.error) callback.reject(new Error(JSON.stringify(message.error)));
      else callback.resolve(message.result);
    }
  });
  await new Promise((resolve, reject) => {
    connection.addEventListener("open", resolve, {once: true});
    connection.addEventListener("error", reject, {once: true});
  });
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = ++sequence;
    responses.set(id, {resolve, reject});
    connection.send(JSON.stringify({id, method, params}));
  });
  connection.addEventListener("message", ({data}) => {
    const message = JSON.parse(data);
    if (message.method !== "Fetch.requestPaused") return;
    const {request, requestId} = message.params;
    if (request.url.startsWith(browserOrigin + "/") || request.url.startsWith("blob:" + browserOrigin + "/")) {
      void send("Fetch.continueRequest", {requestId});
    } else {
      void send("Fetch.failRequest", {requestId, errorReason: "BlockedByClient"});
    }
  });
  async function evaluate(expression) {
    const data = await send("Runtime.evaluate", {expression, returnByValue: true, awaitPromise: true});
    if (data.exceptionDetails) throw new Error(data.exceptionDetails.exception?.description || data.exceptionDetails.text);
    return data.result.value;
  }
  async function wait(expression) {
    for (let i = 0; i < 120; i++) {
      if (await evaluate(expression)) return;
      await delay(75);
    }
    throw new Error("Timed out: " + expression + "; browser errors: " + exceptions.join(", ") + "; status: " + await evaluate("document.querySelector('#state')?.textContent") + "; URL: " + await evaluate("document.URL"));
  }
  const click = selector => evaluate("document.querySelector(" + JSON.stringify(selector) + ").click()");
  const state = value => wait("document.getElementById('state').textContent === " + JSON.stringify(value));
  const visibleText = selector => evaluate("document.querySelector(" + JSON.stringify(selector) + ").textContent");
  const setSize = (width, height) => send("Emulation.setDeviceMetricsOverride", {
    width, height, deviceScaleFactor: 1, mobile: false,
  });
  async function screenshot(name) {
    const shot = await send("Page.captureScreenshot", {format: "png"});
    await fs.writeFile(path.join(artifacts, name + ".png"), Buffer.from(shot.data, "base64"));
  }

  try {
    await send("Page.enable");
    await send("Runtime.enable");
    await send("Network.enable");
    await send("Fetch.enable");
    await send("Page.setDownloadBehavior", {behavior: "allow", downloadPath: downloadDirectory});
    await setSize(1366, 768);
    await send("Page.navigate", {url: browserOrigin + "/"});
    await state("Ready");
    assert.equal(await evaluate("document.querySelectorAll('#pipeline button[data-status=\\\"not-started\\\"]').length"), 8);
    await click("#examples li:nth-child(2) button");
    await evaluate("const e = document.getElementById('source'); e.value += '// edited in browser\\n'; e.dispatchEvent(new Event('input'))");
    assert.equal(await evaluate("document.getElementById('run').disabled"), true);
    await click("#check");
    await state("Check passed");
    assert.equal(await evaluate("document.querySelectorAll('#pipeline button[data-status=\\\"passed\\\"]').length"), 3);
    await click("#tab-tokens");
    await evaluate("const filter = document.querySelector('#inspection input'); filter.value='result'; filter.dispatchEvent(new Event('input'))");
    assert.match(await visibleText("#inspection tbody"), /result/);
    await click("#inspection tbody button");
    assert.equal(await evaluate("e.value.substring(e.selectionStart,e.selectionEnd)"), "result");
    await click("#tab-ast");
    await click("#inspection button[aria-expanded='false']");
    assert.match(await visibleText("#inspection"), /parameters|Block|name/);
    await click("#compile");
    await state("Compilation passed");
    await click("#tab-symbols");
    assert.match(await visibleText("#inspection"), /result/);
    await evaluate("[...document.querySelectorAll('#inspection tbody button')].find(b=>b.textContent.includes('result')).click()");
    assert.match(await visibleText(".reference-list"), /Declaration.*variable/);
    await click("#tab-ir");
    assert.match(await visibleText("#inspection .code-view"), /return/);
    await click("#tab-cfg");
    assert.ok(await evaluate("document.querySelectorAll('.graph-node').length >= 2"));
    await click(".graph-node:nth-of-type(2)");
    assert.match(await visibleText(".graph-detail"), /Open block in Student IR/);
    await click(".graph-detail button");
    assert.ok(await evaluate("document.querySelector('.numbered-line.marked') !== null"));
    await click("#tab-llvm");
    assert.match(await visibleText("#inspection .code-view"), /target triple/);
    await evaluate("[...document.querySelectorAll('#inspection button')].find(b=>b.textContent==='Download').click()");
    await click("#tab-assembly");
    assert.match(await visibleText("#inspection .code-view"), /main:/);
    await evaluate("[...document.querySelectorAll('#inspection button')].find(b=>b.textContent==='Download').click()");
    for (const [name, text] of [["arithmetic.ll", "define i32 @main"], ["arithmetic.s", "main:"]]) {
      const downloaded = path.join(downloadDirectory, name);
      for (let i = 0; i < 30; i++) {
        try { if ((await fs.readFile(downloaded, "utf8")).includes(text)) break; } catch {}
        await delay(100);
      }
      assert.ok((await fs.readFile(downloaded, "utf8")).includes(text));
    }

    await click("#examples li:first-child button");
    await click("#run");
    await state("Execution complete");
    assert.match(await visibleText("#outcome"), /Compilation passed · Program exit 0/);
    await click("#tab-ir");
    await evaluate("const f = document.querySelector('#inspection select'); f.value='main'; f.dispatchEvent(new Event('change'))");
    await screenshot("studio-student-ir-1366");
    await click("#tab-cfg");
    assert.match(await visibleText("#console-log"), /gcc[\s\S]*Exit status: 0/);
    assert.ok(await evaluate("document.body.scrollWidth <= innerWidth"));
    await screenshot("studio-workspace-1366");
    await setSize(1920, 1080);
    await click("#projector");
    assert.ok(await evaluate("document.body.scrollWidth <= innerWidth && document.body.classList.contains('projector')"));
    await screenshot("studio-projector-1920");
    await click("#projector");

    await click("#examples li:nth-last-child(2) button");
    await click("#compile");
    await state("Pipeline failed");
    assert.match(await visibleText("#inspection"), /NAME_ERROR.*2:12/);
    assert.equal(await evaluate("document.querySelectorAll('#pipeline button[data-status=\\\"passed\\\"]').length"), 2);
    assert.equal(await evaluate("document.querySelectorAll('#pipeline button[data-status=\\\"failed\\\"]').length"), 1);
    await click("#inspection .diagnostic button");
    assert.equal(await evaluate("document.querySelectorAll('#gutter .marked').length"), 1);
    assert.equal(await evaluate("e.value.substring(e.selectionStart,e.selectionEnd)"), "later");
    await click("#tab-assembly");
    assert.match(await visibleText("#inspection"), /Compile the source/);
    await click("#tab-diagnostics");
    await setSize(1366, 768);
    await screenshot("studio-diagnostics-1366");
    await click("#verification");
    await wait("document.querySelector('#dialog-content table') !== null");
    assert.match(await visibleText("#dialog-content"), /118\/118 passed/);
    assert.match(await visibleText("#dialog-content"), /11 REVIEW_REQUIRED/);
    await screenshot("studio-verification-1366");
    await send("Input.dispatchKeyEvent", {type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27});
    await send("Input.dispatchKeyEvent", {type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27});
    await wait("!document.getElementById('dialog').open");
    await evaluate("document.getElementById('tab-tokens').focus()");
    await send("Input.dispatchKeyEvent", {type: "keyDown", key: "ArrowRight", code: "ArrowRight", windowsVirtualKeyCode: 39});
    await send("Input.dispatchKeyEvent", {type: "keyUp", key: "ArrowRight", code: "ArrowRight", windowsVirtualKeyCode: 39});
    assert.equal(await evaluate("document.activeElement.id"), "tab-ast");
    assert.deepEqual(exceptions, []);
    assert.ok(requested.every(url => url.startsWith(browserOrigin + "/") || url.startsWith("blob:" + browserOrigin + "/")));
    console.log("Edge browser workflows passed: editor, check/compile, token selection, AST expansion, symbols, IR/CFG, LLVM/assembly downloads, trusted run, diagnostic source navigation, keyboard tabs/dialog, verification dialog, 1366×768/1920×1080, non-loopback page requests blocked.");
    console.log("Browser: " + await evaluate("navigator.userAgent"));
  } finally {
    connection.close();
    await fetch(debug + "/json/close/" + target.id);
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
