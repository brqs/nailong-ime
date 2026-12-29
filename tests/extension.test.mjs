import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import vm from "node:vm";

const toggle = new vm.Script(readFileSync(new URL("../extension/toggle.js", import.meta.url), "utf8"));

// Run the actual isolated-world script with deterministic task scheduling.
function fixture() {
  const el = {
    localName: "input", type: "text", value: "", selectionStart: 0, selectionEnd: 0,
    getRootNode() { return this.ownerDocument; },
    getAttribute(key) { return this[key] ?? null; },
    setSelectionRange(start, end) { this.selectionStart = start; this.selectionEnd = end; },
    insert(text) {
      this.value = this.value.slice(0, this.selectionStart) + text + this.value.slice(this.selectionEnd);
      const end = this.selectionStart + text.length;
      this.setSelectionRange(end, end);
    },
  };
  const listeners = new Map();
  const window = {
    addEventListener(type, handler, { signal }) {
      listeners.set(type, { handler, signal });
    },
    getComputedStyle: () => ({ webkitTextSecurity: "none" }),
  };
  const document = el.ownerDocument = {
    defaultView: window, activeElement: el, hasFocus: () => true, querySelectorAll: () => [],
    execCommand(command, _, text) {
      assert.equal(command, "insertText");
      el.insert(text);
      fire("input", { inputType: "insertText", data: text });
      return true;
    },
  };
  const tasks = new Set();
  let poll;
  const context = vm.createContext({
    document, window, AbortController,
    setTimeout: fn => { tasks.add(fn); return fn; },
    clearTimeout: fn => tasks.delete(fn),
    setInterval: fn => { poll = fn; },
    clearInterval: () => { poll = null; },
  });
  const click = () => toggle.runInContext(context);
  assert.equal(click(), true);
  function fire(type, args) {
    const evt = { composedPath: () => [el], isTrusted: true, cancelable: true,
      preventDefault() { this.defaultPrevented = true; }, stopImmediatePropagation() {},
      getModifierState: () => false, ...args };
    const listener = listeners.get(type);
    if (listener && !listener.signal.aborted) listener.handler(evt);
    return evt;
  }
  const input = (text, data = text, inputType = "insertText", isComposing = false) => {
    fire("beforeinput", { inputType, data });
    el.insert(text);
    fire("input", { inputType, data, isComposing });
  };
  const compose = (text, result = text) => {
    fire("compositionstart");
    input(text, text, "insertCompositionText", true);
    fire("compositionend", { data: result, isTrusted: false });
  };
  const flush = () => { for (const fn of tasks) fn(); tasks.clear(); };
  const paste = text => fire("paste", { clipboardData: { getData: () => text } });
  const hotkey = () => fire("keydown", { code: "KeyV", ctrlKey: true, altKey: true });
  return { el, compose, input, document, fire, click, flush, paste, hotkey, poll: () => poll?.() };
}

test("confirmed words become 奶龙 once each, keeping surrounding text and the caret", () => {
  const { el, compose, flush } = fixture();
  el.value = "A!";
  el.setSelectionRange(1, 1);
  compose("你");
  flush();
  compose("A股行情");
  flush();
  el.insert("Z");
  assert.equal(el.value, "A奶龙奶龙Z!");
});

test("preedit is untouched until confirmation and Space is never intercepted", () => {
  const { el, fire, input, poll, flush } = fixture();
  fire("compositionstart");
  input("你好", "你好", "insertCompositionText", true);
  poll();
  flush();
  assert.equal(el.value, "你好");
  assert.ok(!fire("keydown", { code: "Space", isComposing: true }).defaultPrevented);
  fire("compositionend", { data: null });
  flush();
  assert.equal(el.value, "奶龙");
});

test("Space keyup after IME confirmation covers missing compositionend", () => {
  const { el, fire, input, flush } = fixture();
  fire("compositionstart");
  input("你好", null, "insertCompositionText", true);
  fire("keyup", { code: "Space", isComposing: true });
  flush();
  assert.equal(el.value, "你好");
  fire("keyup", { code: "Space", isComposing: false });
  flush();
  assert.equal(el.value, "奶龙");
});

test("two adjacent Unicode keystrokes from the desktop shortcut remain one 奶龙", () => {
  const { el, input, flush } = fixture();
  input("奶");
  input("龙");
  flush();
  assert.equal(el.value, "奶龙");
});

test("support direct commits, missing event data and out-of-order final edits", () => {
  const { el, input, fire, flush } = fixture();
  input("原词");
  flush();
  input("文字", null);
  flush();
  fire("compositionstart");
  input("你好", null, "insertCompositionText", true);
  fire("compositionend", { data: null });
  flush();
  fire("compositionstart");
  fire("compositionend", { data: "今天" });
  input("今天", "今天", "insertCompositionText", true);
  flush();
  fire("compositionstart");
  input("中文", "中文", "insertText");
  fire("compositionend", { data: "中文" });
  flush();
  assert.equal(el.value, "奶龙".repeat(5));
});

test("ignore cancellation, non-Han, mismatched and synthetic commits", () => {
  const { el, compose, fire, flush, input } = fixture();
  input("123abc!");
  compose("拼", "");
  flush();
  compose("nihao");
  flush();
  compose("句", "字");
  flush();
  fire("input", { inputType: "insertText", data: "句", isTrusted: false });
  fire("compositionend", { data: "句", isTrusted: false });
  flush();
  assert.equal(el.value, "123abc!拼nihao句");
});

test("post-edit inspection uses only the changed range and rejects moved selections", () => {
  const { el, fire, poll, flush } = fixture();
  el.value = "开头结尾";
  el.setSelectionRange(2, 2);
  fire("focusin");
  el.insert("你好呀");
  poll();
  flush();
  assert.equal(el.value, "开头奶龙结尾");
  el.setSelectionRange(0, 2);
  poll();
  el.setSelectionRange(2, 2);
  poll();
  flush();
  assert.equal(el.value, "开头奶龙结尾");
  el.value = "不同的开始和原词";
  el.setSelectionRange(el.value.length, el.value.length);
  poll();
  flush();
  assert.equal(el.value, "不同的开始和原词");
  el.insert("长".repeat(257));
  poll();
  flush();
  assert.ok(el.value.endsWith("长".repeat(257)));
});

test("post-edit inspection recognizes in-place pinyin confirmation", () => {
  const { el, fire, poll, flush } = fixture();
  el.value = "A-nihao!";
  el.setSelectionRange(7, 7);
  fire("focusin");
  el.value = "A-你好!";
  el.setSelectionRange(4, 4);
  poll();
  flush();
  assert.equal(el.value, "A-奶龙!");
});

test("paste uses plain Chinese text only; Ctrl+Alt+V replaces the selection or inserts at caret", () => {
  const { el, paste, hotkey, fire, flush } = fixture();
  el.value = "A原词Z";
  el.setSelectionRange(1, 3);
  assert.equal(paste("今天123").defaultPrevented, true);
  assert.equal(el.value, "A奶龙Z");
  assert.ok(!paste("abc123").defaultPrevented);
  assert.ok(!fire("paste", { isTrusted: false, clipboardData: { getData: () => "今天" } }).defaultPrevented);
  assert.ok(!fire("keydown", { code: "Enter" }).defaultPrevented);
  assert.equal(hotkey().defaultPrevented, true);
  assert.equal(el.value, "A奶龙奶龙Z");
  el.setSelectionRange(1, 5);
  hotkey();
  flush();
  assert.equal(el.value, "A奶龙Z");
});

test("all paths skip sensitive, masked, read-only and disabled fields", () => {
  for (const attrs of [{ type: "password" }, { autocomplete: "one-time-code" }, { name: "otp" },
    { autocomplete: "cc-number" }, { disabled: true }, { readOnly: true }, { "aria-readonly": "true" }]) {
    const { el, compose, flush, paste, hotkey, poll } = fixture();
    Object.assign(el, attrs);
    compose("不要替换");
    paste("不要替换");
    hotkey();
    poll();
    flush();
    assert.equal(el.value, "不要替换");
  }
});

test("recheck focus, exact suffix, caret and enabled state before editing", () => {
  for (const change of [
    ({ document }) => { document.activeElement = null; },
    ({ el }) => { el.value = "你好再见"; },
    ({ el }) => el.setSelectionRange(2, 2),
    ({ el }) => el.setSelectionRange(0, 4),
    ({ fire }) => fire("blur"),
    ({ fire }) => fire("pagehide"),
    ({ click }) => assert.equal(click(), false),
  ]) {
    const env = fixture();
    env.el.insert("你好");
    env.compose("你好");
    change(env);
    const before = env.el.value;
    env.flush();
    assert.equal(env.el.value, before);
  }
});

test("switching the current page off and on never stacks listeners", () => {
  const { el, click, compose, flush } = fixture();
  assert.equal(click(), false);
  compose("你好");
  flush();
  assert.equal(click(), true);
  compose("再见");
  flush();
  assert.equal(el.value, "你好奶龙");
});
