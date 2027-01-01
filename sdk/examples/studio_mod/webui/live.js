ZMod.text("state","点击刷新，读取当前目标的请求次数。");
ZMod.on("refresh", async () => {
  ZMod.text("state","正在读取…");
  try {
    const counts = await ZMod.call("studio@1/counts");
    ZMod.text("python",counts.python);
    ZMod.text("lua",counts.lua);
    ZMod.text("state","已更新 · " + new Date().toLocaleTimeString());
  } catch {
    ZMod.text("state","读取失败，请确认 Studio 已启用且只有一个目标在线。");
  }
});
