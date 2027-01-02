const {chromium}=require('playwright-core')
const {pathToFileURL}=require('node:url')
const fs=require('node:fs'),assert=require('node:assert')
;(async()=>{
 const b=await chromium.launch({channel:'msedge',headless:true})
 try{
 const page=await b.newPage({viewport:{width:1280,height:950}})
 page.setDefaultTimeout(5000)
 const errors=[]
 page.on('pageerror',e=>{errors.push(e.message);console.error(e)})
 await page.goto(pathToFileURL('build/Hertz.html').href)
 const wait=()=>page.waitForFunction(()=>ready)
 await wait()
 await page.click('#play')
 await page.evaluate(()=>{
  window.probe=ctx.createAnalyser()
  master.connect(window.probe)
 })
 await page.waitForTimeout(260)
 await page.screenshot({path:'build/desktop.png',fullPage:true})
 for(const k of ['B','X','A','X']){
  await page.click('#'+k)
  await page.waitForTimeout(60)
  assert(await page.evaluate(()=>ctx.state==='running'&&source[picked()][1].gain.value>.99&&source[1-picked()][1].gain.value<.01))
  const peak=await page.evaluate(()=>{
   const y=new Float32Array(probe.fftSize)
   probe.getFloatTimeDomainData(y)
   return Math.max(...y.map(Math.abs))
  })
  assert(peak>.001&&peak<.1)
 }
 await page.click('#guessB')
 assert(await page.isDisabled('#guessA'))
 await page.click('#play')
 await page.uncheck('#match')
 await wait()
 assert(await page.evaluate(()=>Math.abs(pair[0].reduce((s,v)=>s+v*v,0)-pair[1].reduce((s,v)=>s+v*v,0))>1))
 await page.check('#match')
 await wait()
 await page.selectOption('#wave',{index:3})
 await wait()
 await page.locator('#shared input').first().press('ArrowRight')
 await wait()
 assert.equal(await page.evaluate(()=>vals[1]),221)
 for(let j=0;j<10;j++){
  await page.selectOption('#preset',{index:j})
  await wait()
  const info=await page.evaluate(()=>pair.map(t=>Math.sqrt(t.reduce((sum,x)=>sum+x*x,0)/t.length)))
  assert(Math.abs(info[0]-info[1])<1e-5 && info[0]>.01)
  console.log(j,info)
 }
 await page.selectOption('#preset',{index:0})
 await wait()
 for(const k of ['A','B']){
  const download=page.waitForEvent('download')
  await page.click('#wav'+k)
  const d=await download
  await d.saveAs('build/'+d.suggestedFilename())
  assert.equal(fs.statSync('build/'+d.suggestedFilename()).size,480044)
 }
 await page.setViewportSize({width:390,height:844})
 await page.screenshot({path:'build/mobile.png',fullPage:true})
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=390))
 assert.deepStrictEqual(errors,[])
 }finally{await b.close()}
})()
