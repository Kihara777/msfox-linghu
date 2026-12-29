// node linghu-v2-check.cjs /path/to/chromium — 只在临时目录渲染测试副本，不写回原型。
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),{execFileSync}=require('node:child_process'),assert=require('node:assert/strict');
const read=name=>fs.readFileSync(path.join(__dirname,name),'utf8');
const html=read('linghu-models-v2.html');
assert.deepEqual(JSON.parse(html.match(/<script type="application\/json" id="catalog">(.*?)<\/script>/s)[1]),JSON.parse(read('linghu-models-v2.json')),'嵌入清单与独立 JSON 不一致');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'linghu-check-')),file=path.join(dir,'offline.html');
fs.writeFileSync(file,html.replace('</html>',`<script>${read('linghu-v2-tests.js')}</script></html>`));
const dom=execFileSync(process.argv[2]||'chromium',['--headless','--disable-gpu','--disable-background-networking','--user-data-dir='+dir+'/profile','--window-size=1040,650','--virtual-time-budget=14000','--dump-dom','file://'+file],{encoding:'utf8',stdio:['ignore','pipe','pipe'],timeout:30000});
const result=dom.match(/<title>(.*?)<\/title>/s)?.[1]||'未产生测试结果';console.log(result);assert.match(result,/^PASS \d+ checks, \d+ layouts, max height 650$/);
