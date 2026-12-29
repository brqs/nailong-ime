// Optional Playwright smoke test. See extension/README.md for the offline run.
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";

const { chromium } = createRequire(import.meta.url)("playwright");
const dir = fileURLToPath(new URL("../extension", import.meta.url));
const context = await chromium.launchPersistentContext("", {
  channel: "chromium", headless: true, offline: true,
  executablePath: process.env.CHROMIUM_PATH || undefined,
  ignoreDefaultArgs: ["--disable-extensions"],
  args: ["--disable-background-networking", "--host-resolver-rules=MAP * ~NOTFOUND",
    "--enable-unsafe-extension-debugging", "--disable-extensions-except=" + dir, "--load-extension=" + dir],
});
try {
  // The local fixture exclusively uses the headless browser's in-memory clipboard.
  const origin = "https://nailong.invalid";
  await context.grantPermissions(["clipboard-read", "clipboard-write"], { origin });
  await context.route("**/*", route => route.fulfill({
    contentType: "text/html; charset=utf-8",
    body: `<!doctype html><input id=box><textarea id=area></textarea><div id=rich contenteditable></div>
      <input type=password id=secret><input id=otp autocomplete=one-time-code>
      <iframe srcdoc="<input id=frame>"></iframe><div id=host></div>
      <script>host.attachShadow({mode:"open"}).innerHTML='<input id="shadow">'</script>`,
  }));
  const worker = context.serviceWorkers()[0] || await context.waitForEvent("serviceworker", { timeout: 5000 });
  const id = new URL(worker.url()).hostname;
  const browser = await context.browser().newBrowserCDPSession();
  const page = context.pages()[0];
  const errors = [];
  page.on("pageerror", error => errors.push(error.message));
  const cdp = await context.newCDPSession(page);
  await page.goto(origin + "/demo");
  const { targetInfos } = await browser.send("Target.getTargets", { filter: [{ type: "tab" }] });
  const targetId = targetInfos.find(t => t.url === page.url()).targetId;
  const badge = () => worker.evaluate(async () => {
    const [tab] = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
    return chrome.action.getBadgeText({ tabId: tab.id });
  });
  async function click(expected) {
    await browser.send("Extensions.triggerAction", { id, targetId });
    for (let i = 0; i < 30 && await badge() !== expected; i++) await page.waitForTimeout(30);
    assert.equal(await badge(), expected);
  }
  const mod = process.platform === "darwin" ? "Meta" : "Control";
  const content = el => el.evaluate(e => e.value ?? e.textContent);
  const insert = text => cdp.send("Input.insertText", { text });
  async function commit(text) {
    await cdp.send("Input.imeSetComposition", { text: "nihao", selectionStart: 5, selectionEnd: 5 });
    await insert(text);
    await page.waitForTimeout(40);
  }
  const box = page.locator("#box");
  await box.focus();
  await commit("你好");
  assert.equal(await content(box), "你好");
  await click("开");
  for (const field of [box, page.locator("#area"), page.locator("#rich"), page.locator("#shadow"),
    page.frameLocator("iframe").locator("#frame")]) {
    await field.fill("");
    await field.focus();
    await insert("A");
    await commit("你好");
    await commit("今天怎么样");
    await insert("Z");
    assert.equal(await content(field), "A奶龙奶龙Z", String(field));
  }
  await box.fill("");
  await insert("汉字");
  await page.waitForTimeout(40);
  assert.equal(await content(box), "奶龙");
  await page.keyboard.press(mod + "+z");
  await page.waitForTimeout(220);
  assert.equal(await content(box), "汉字");
  await page.keyboard.press(mod + "+a");
  await page.keyboard.press("Control+Alt+v");
  assert.equal(await content(box), "奶龙");
  await page.keyboard.press("Control+Alt+v");
  assert.equal(await content(box), "奶龙奶龙");

  // Simulate a plain field that changes without dispatching any IME/input events.
  await box.evaluate(e => { e.value = "旧文"; e.setSelectionRange(1, 1); });
  await page.waitForTimeout(220);
  await box.evaluate(e => e.setRangeText("你好", 1, 1, "end"));
  await page.waitForTimeout(220);
  assert.equal(await content(box), "旧奶龙文");

  const write = text => page.evaluate(t => navigator.clipboard.writeText(t), text);
  const read = () => page.evaluate(() => navigator.clipboard.readText());
  await write("中文原文");
  for (const field of [box, page.locator("#area"), page.locator("#rich")]) {
    await field.fill("");
    await field.focus();
    await page.keyboard.press(mod + "+v");
    assert.equal(await content(field), "奶龙", "paste in " + field);
    assert.equal(await read(), "中文原文");
  }
  await box.fill("");
  await cdp.send("Input.dispatchKeyEvent", { type: "rawKeyDown", commands: ["Paste"] });
  assert.equal(await content(box), "奶龙", "browser Paste command");
  for (const id of ["#secret", "#otp"]) {
    const field = page.locator(id);
    await field.focus();
    await commit("你好");
    await page.keyboard.press(mod + "+v");
    await page.keyboard.press("Control+Alt+v");
    assert.equal(await content(field), "你好中文原文");
  }
  await write("hello123");
  await box.fill("");
  await page.keyboard.press(mod + "+v");
  await page.waitForTimeout(220);
  assert.equal(await content(box), "hello123");
  await page.evaluate(() => history.pushState({}, "", "/other"));
  assert.equal(await badge(), "开");
  await click("");
  await box.fill("");
  await commit("原文");
  assert.equal(await content(box), "原文");
  await click("开");
  await page.reload();
  assert.equal(await badge(), "");
  assert.deepEqual(errors, []);
  console.log("Chromium: IME, direct edit, post-edit fallback, undo, shortcut, paste, frames and toggle passed.");
} finally {
  await context.close();
}
