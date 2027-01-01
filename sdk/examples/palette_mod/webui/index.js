const colors = JSON.parse(ZMod.resources["palette.names"]);
["green","red","blue"].forEach((id,i)=>{
  ZMod.on(id,()=>ZMod.text("current",colors[i].join("  ·  ")));
});
ZMod.text("current",colors[0].join("  ·  "));
