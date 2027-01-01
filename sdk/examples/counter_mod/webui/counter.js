ZMod.text("state", "先在 Counter 面板点击 Add，再读取计数。");
ZMod.on("refresh", async () => {
  ZMod.text("state", "读取中…");
  try {
    const result = await ZMod.call("counter@1/status");
    ZMod.text("count", result.count);
    ZMod.text("step", result.step);
    ZMod.text("state", "已更新。下次点击时重新读取。");
  } catch {
    ZMod.text("count", "—");
    ZMod.text("step", "—");
    ZMod.text("state", "读取失败。请检查本地控制端口和在线目标，再重试。");
  }
});
