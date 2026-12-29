import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import vm from "node:vm";

const toggle = new vm.Script(readFileSync(new URL("../extension/toggle.js", import.meta.url), "utf8"));

// Exercise the actual injected script without browser or npm dependencies.
function fixture() {
  class HTMLInputElement {
    type = "text";
    value = "";
    selectionStart = 0;
    selectionEnd = 0;
    getAttribute(key) { return this[key] ?? null; }
    setSelectionRange(start, end) { this.selectionStart = start; this.selectionEnd = end; }
    insert(text) {
      this.value = this.value.slice(0, this.selectionStart) + text + this.value.slice(this.selectionEnd);
      const end = this.selectionStart + text.length;
      this.setSelectionRange(end, end);
    }
  }

  const el = new HTMLInputElement();
  const listeners = new Map();
  const window = {
    addEventListener(type, handler, { signal }) {
      listeners.set(type, handler);
      signal.addEventListener("abort", () => listeners.delete(type));
    },
  };
  const document = {
    ...window,
    activeElement: el,
    hasFocus: () => true,
    execCommand(command, _, text) {
      assert.equal(command, "insertText");
      el.insert(text);
      return true;
    },
  };
  let timer;
  const context = vm.createContext({
    document, window, HTMLInputElement, HTMLTextAreaElement: class {}, AbortController,
    getComputedStyle: () => ({ webkitTextSecurity: "none" }),
    setTimeout: fn => timer = fn,
    clearTimeout: () => { timer = null; },
  });
  const click = () => toggle.runInContext(context);
  assert.equal(click(), true);
  const fire = (type, args) => listeners.get(type)?.({ target: el, isTrusted: true, ...args });
  const compose = (data, { start = true, result = data, trusted = true } = {}) => {
    if (start) fire("compositionstart", { isTrusted: trusted });
    el.insert(data);
    fire("input", { inputType: "insertCompositionText", data });
    fire("compositionend", { data: result, isTrusted: false });
  };
  const flush = () => { const fn = timer; timer = null; fn?.(); };
  return { el, compose, document, fire, click, flush };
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

test("ignore ordinary input, cancellation, non-Han input and mismatched or untrusted events", () => {
  const { el, compose, fire, flush } = fixture();
  el.insert("粘贴");
  fire("input", { inputType: "insertFromPaste", data: "粘贴" });
  flush();
  compose("拼", { result: "" });
  flush();
  compose("abc");
  flush();
  compose("词", { start: false });
  flush();
  compose("句", { result: "字" });
  flush();
  compose("文", { trusted: false });
  flush();
  assert.equal(el.value, "粘贴拼abc词句文");
});

test("ignore sensitive and non-editable fields", () => {
  for (const attrs of [{ type: "password" }, { autocomplete: "one-time-code" },
    { autocomplete: "cc-number" }, { disabled: true }, { readOnly: true }]) {
    const { el, compose, flush } = fixture();
    Object.assign(el, attrs);
    compose("不要替换");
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
