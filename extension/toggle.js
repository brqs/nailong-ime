// The isolated world is shared by successive toolbar clicks in this document.
(() => {
  if (globalThis.stopNailong) {
    globalThis.stopNailong();
    return false;
  }

  const controller = new AbortController();
  const options = { capture: true, signal: controller.signal };
  const replacement = "奶龙";
  let field = null;
  let lastCompositionText = null;
  let pending;

  function clear() {
    field = null;
    lastCompositionText = null;
    clearTimeout(pending);
  }

  function eligible(el) {
    if (!document.hasFocus() || document.activeElement !== el ||
        el.disabled || el.readOnly || el.getAttribute("aria-readonly") === "true" ||
        /password|one-time-code|cc-/i.test(el.getAttribute("autocomplete")) ||
        getComputedStyle(el).webkitTextSecurity !== "none") return false;
    return (el instanceof HTMLInputElement && ["text", "search"].includes(el.type)) ||
      el instanceof HTMLTextAreaElement || el.isContentEditable;
  }

  // Snapshot only the location. Skip rich text spanning several nodes.
  function caret(el, text) {
    if (!eligible(el)) return;
    if (el.isContentEditable) {
      const sel = window.getSelection();
      const node = sel?.anchorNode;
      if (sel?.isCollapsed && node?.nodeType === Node.TEXT_NODE && el.contains(node) &&
          node.data.slice(0, sel.anchorOffset).endsWith(text)) {
        return { node, end: sel.anchorOffset };
      }
    } else if (el.selectionStart === el.selectionEnd &&
               el.value.slice(0, el.selectionEnd).endsWith(text)) {
      return { node: el, end: el.selectionEnd };
    }
  }

  function replace(el, text, original) {
    const current = caret(el, text);
    if (current?.node !== original.node || current.end !== original.end) return;
    const { node, end } = current;
    const select = start => {
      if (node === el) el.setSelectionRange(start, end);
      else window.getSelection().setBaseAndExtent(node, start, node, end);
    };
    select(end - text.length);
    // Chromium's native edit preserves undo history and fires an input event.
    if (!document.execCommand("insertText", false, replacement)) select(end);
  }

  document.addEventListener("compositionstart", e => {
    clear();
    if (e.isTrusted && eligible(e.target)) field = e.target;
  }, options);

  document.addEventListener("input", e => {
    if (!e.isTrusted) return;
    if (field === e.target && e.inputType === "insertCompositionText") {
      lastCompositionText = e.data;
    } else {
      clear();
    }
  }, options);

  document.addEventListener("compositionend", e => {
    const el = field;
    const text = lastCompositionText;
    clear();
    // Chromium can mark the final event untrusted. Require the matching
    // trusted compositionstart and insertCompositionText events instead.
    if (!el || el !== e.target || !text || text !== e.data ||
        text === replacement || !/\p{Script=Han}/u.test(text)) return;
    const original = caret(el, text);
    if (original) pending = setTimeout(() => replace(el, text, original), 0);
  }, options);

  window.addEventListener("blur", clear, options);
  globalThis.stopNailong = () => {
    clear();
    controller.abort();
    delete globalThis.stopNailong;
  };
  window.addEventListener("pagehide", globalThis.stopNailong, options);
  return true;
})();
