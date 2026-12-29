async function indicate(tabId, text, title) {
  await Promise.all([
    chrome.action.setBadgeBackgroundColor({ tabId, color: text === "开" ? "#197048" : "#92440B" }),
    chrome.action.setBadgeText({ tabId, text }),
    chrome.action.setTitle({ tabId, title }),
  ]);
}

const off = tabId => indicate(tabId, "", "奶龙选词 · 点击在本页开启");

chrome.action.onClicked.addListener(async ({ id: tabId }) => {
  try {
    const [frame] = await chrome.scripting.executeScript({
      target: { tabId },
      files: ["toggle.js"],
    });
    if (frame.result) await indicate(tabId, "开", "奶龙选词 · 本页开启，Ctrl+Alt+V 直接输入，点击关闭");
    else await off(tabId);
  } catch {
    await indicate(tabId, "×", "奶龙选词 · 无法在此页使用，请打开普通网页").catch(() => {});
  }
});
