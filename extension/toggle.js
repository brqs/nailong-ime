// Isolated-world state is local to the page where the toolbar was clicked.
(() => {
  if (globalThis.stopNailong) {
    globalThis.stopNailong();
    return false;
  }

  const controller = new AbortController();
  const options = { capture: true, signal: controller.signal };
  const replacement = "奶龙";
  const han = /\p{Script=Han}/u;
  const installed = new WeakSet();
  let composition, before, pending, recentEnd, baseline, firstChar;

  function clear() {
    composition = before = recentEnd = firstChar = null;
    clearTimeout(pending);
  }

  function eligible(el) {
    if (!el?.ownerDocument?.defaultView || !el.ownerDocument.hasFocus() || el.getRootNode().activeElement !== el ||
        el.disabled || el.readOnly || el.getAttribute("aria-readonly") === "true" ||
        /password|one-time-code|cc-/i.test(el.getAttribute("autocomplete")) ||
        /^(password|passcode|passwd|otp|cvv|cvc|pin)$/i.test(el.name)) return false;
    const mask = el.ownerDocument.defaultView.getComputedStyle(el).webkitTextSecurity;
    if (mask && mask !== "none") return false;
    return (el.localName === "input" && ["text", "search"].includes(el.type)) ||
      el.localName === "textarea" || el.isContentEditable;
  }

  function target(event) {
    const el = event.composedPath()[0];
    const active = el?.getRootNode?.().activeElement;
    if (active?.isContentEditable && active.contains(el)) return active;
    return el;
  }

  function selection(el) {
    const root = el.getRootNode();
    return root.getSelection?.() ?? el.ownerDocument.getSelection();
  }

  // For rich text never traverse nodes looking for a match in earlier paragraphs.
  function position(el) {
    if (!eligible(el)) return;
    if (!el.isContentEditable) {
      return { node: el, start: el.selectionStart, end: el.selectionEnd, length: el.value.length };
    }
    const sel = selection(el);
    const node = sel?.anchorNode;
    if (sel?.isCollapsed && node?.nodeType === 3 && el.contains(node)) {
      return { node, start: sel.anchorOffset, end: sel.anchorOffset, length: node.length };
    }
  }

  function insert(el) {
    if (!eligible(el)) return false;
    if (el.isContentEditable) {
      const sel = selection(el);
      if (!el.contains(sel?.anchorNode) || !el.contains(sel?.focusNode)) return false;
    } else if (el.maxLength >= 0 &&
               el.value.length - (el.selectionEnd - el.selectionStart) + replacement.length > el.maxLength) {
      return false;
    }
    // Chromium's edit command integrates with native undo and sends input.
    if (el.ownerDocument.execCommand("insertText", false, replacement)) return true;
    if (el.isContentEditable) return false;
    el.setRangeText(replacement, el.selectionStart, el.selectionEnd, "end");
    el.dispatchEvent(new InputEvent("input", { bubbles: true, composed: true,
      inputType: "insertText", data: replacement }));
    return true;
  }

  function suffix(el, pos, length) {
    const value = pos.node === el ? el.value : pos.node.data;
    return value.slice(pos.end - length, pos.end);
  }

  // Some controls expose a changed value without input data. Retain only two
  // short anchors around the last caret, and infer at most 256 new characters.
  function sample(el) {
    if (el?.isContentEditable || !eligible(el)) return null;
    const pos = position(el);
    return { ...pos,
      left: el.value.slice(Math.max(0, pos.start - 16), pos.start),
      right: el.value.slice(pos.end, pos.end + 16) };
  }

  function inspect() {
    if (composition || !baseline) return;
    const prev = baseline;
    const el = prev.node;
    baseline = sample(el);
    if (!baseline || baseline.start !== baseline.end ||
        baseline.length - baseline.end !== prev.length - prev.end ||
        baseline.right !== prev.right || (prev.start !== prev.end && baseline.length === prev.length)) return;
    const from = prev.start - prev.left.length;
    if (baseline.end <= from || baseline.end - prev.start > 256) return;
    const left = el.value.slice(from, baseline.end);
    let shared = 0;
    while (shared < prev.left.length && prev.left[shared] === left[shared]) shared++;
    // Allow a visible pinyin preedit to be replaced in-place. A changed
    // non-Latin prefix is not sufficient evidence of a new commit.
    if (!/^[a-z'’]*$/i.test(prev.left.slice(shared))) return;
    const added = left.slice(shared);
    if (added && added.length <= 256) schedule(el, added);
  }

  function schedule(el, text, previous, delay = 0) {
    clearTimeout(pending);
    const pos = position(el);
    if (!pos || pos.start !== pos.end) return;
    // If InputEvent.data is missing, infer only an exact contiguous insertion.
    if (!text && previous?.node === pos.node && previous.start < pos.end &&
        pos.end - previous.start <= 256 &&
        pos.length - pos.end === previous.length - previous.end) {
      text = suffix(el, pos, pos.end - previous.start);
    }
    if (!text || text === replacement || !han.test(text) ||
        pos.end < text.length ||
        suffix(el, pos, text.length) !== text) return;

    pending = setTimeout(() => {
      const now = position(el);
      if (now?.node !== pos.node || now.start !== pos.end || now.end !== pos.end ||
          now.length !== pos.length || suffix(el, now, text.length) !== text) return;
      const select = start => {
        if (now.node === el) el.setSelectionRange(start, pos.end);
        else selection(el).setBaseAndExtent(now.node, start, now.node, pos.end);
      };
      select(pos.end - text.length);
      if (!insert(el)) select(pos.end);
    }, delay);
  }

  function install(doc) {
    if (!doc || installed.has(doc)) return;
    installed.add(doc);
    const on = (type, fn) => doc.defaultView.addEventListener(type, fn, options);

    on("focusin", e => { baseline = sample(target(e)); });
    on("keyup", e => {
      if (e.isTrusted && e.code === "Space" && e.isComposing === false &&
          composition && composition.el === target(e)) {
        // A confirmed edit can arrive without compositionend. Never consume
        // Space or change text while the keyboard still reports composition.
        const { el, start } = composition;
        clear();
        schedule(el, null, start);
        baseline = sample(el);
      } else inspect();
    });
    on("selectionchange", inspect);
    if (eligible(doc.activeElement)) baseline = sample(doc.activeElement);

    on("compositionstart", e => {
      if (!e.isTrusted) return;
      clear();
      const el = target(e);
      if (eligible(el)) composition = { el, start: position(el) };
    });

    on("beforeinput", e => {
      if (!e.isTrusted) return;
      const el = target(e);
      before = eligible(el) ? { el, start: position(el), data: e.data } : null;
    });

    on("input", e => {
      if (!e.isTrusted) return;
      const el = target(e);
      const prior = before?.el === el ? before : null;
      before = null;
      if (!eligible(el)) return clear();
      const data = e.data ?? prior?.data;
      const justEnded = recentEnd?.el === el && recentEnd.data === data;
      if (!justEnded && (e.isComposing ||
          (e.inputType === "insertCompositionText" && composition?.el === el && e.isComposing !== false))) {
        if (composition?.el !== el) composition = { el, start: prior?.start };
        composition.data = data;
        composition.changed = true;
        return;
      }
      // Microsoft Pinyin can finish with insertText, with or without a
      // surrounding composition, or deliver this event after compositionend.
      const start = composition?.el === el ? composition.start : prior?.start;
      // SendInput can deliver the desktop shortcut's 奶 and 龙 separately.
      const direct = e.inputType === "insertText" && !composition;
      const pair = direct && data === "龙" && firstChar?.node === el &&
        firstChar.end + 1 === el.selectionEnd && el.value.slice(firstChar.end - 1, el.selectionEnd) === replacement;
      clear();
      if (!pair && ["insertText", "insertCompositionText", "insertFromPaste"].includes(e.inputType)) {
        if (direct && data === "奶") firstChar = position(el);
        if (!data && !start) inspect();
        else schedule(el, data, start, firstChar ? 40 : 0);
      }
      baseline = sample(el);
    });

    on("compositionend", e => {
      const el = target(e);
      const session = composition;
      if (session?.el !== el) return;
      clear();
      baseline = sample(el);
      // Chromium sometimes marks compositionend itself untrusted. Require
      // either a trusted edit during this session or a trusted end event.
      if ((!session.changed && !e.isTrusted) || e.data === "") return;
      const data = e.data ?? session.data;
      recentEnd = { el, data };
      setTimeout(() => { recentEnd = null; }, 0);
      schedule(el, data, session.start);
    });

    on("paste", e => {
      if (!e.isTrusted || e.defaultPrevented || !e.cancelable) return;
      clear();
      const el = target(e);
      if (!eligible(el) || e.clipboardData?.files?.length) return;
      const text = e.clipboardData?.getData("text/plain");
      if (text && han.test(text) && insert(el)) {
        e.preventDefault();
        e.stopImmediatePropagation();
      }
    });

    on("keydown", e => {
      if (!e.isTrusted || e.defaultPrevented) return;
      const el = target(e);
      if (e.isComposing || composition?.el === el) return;
      baseline = sample(el);
      if (e.code !== "KeyV" ||
          !e.ctrlKey || !e.altKey || e.shiftKey || e.metaKey || e.getModifierState("AltGraph")) return;
      if (!eligible(el)) return;
      clear();
      if (e.repeat || insert(el)) {
        e.preventDefault();
        e.stopImmediatePropagation();
      }
    });

    on("blur", () => { baseline = null; clear(); });
    // Same-origin frame documents are accessible with activeTab alone.
    const frame = el => {
      if (el?.localName === "iframe" || el?.localName === "frame") install(el.contentDocument);
    };
    on("load", e => frame(e.target));
    doc.querySelectorAll("iframe,frame").forEach(frame);
  }

  const poll = setInterval(inspect, 150);
  globalThis.stopNailong = () => {
    clearInterval(poll);
    baseline = null;
    clear();
    controller.abort();
    delete globalThis.stopNailong;
  };
  window.addEventListener("pagehide", globalThis.stopNailong, options);
  install(document);
  return true;
})();
