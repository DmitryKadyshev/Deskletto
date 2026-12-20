// Run with playwright-core and an installed Chromium. All HTTP is intercepted.
const { chromium } = require('playwright-core')
const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const html = fs.readFileSync(path.join(__dirname, '../web/dashboard.html'), 'utf8')
const origin = 'http://192.0.2.1:8080'
const password = 'example-owner'
const voice = () => ({enabled:true,base:'http://192.0.2.2/v1',model:'test',has_key:true})

async function mock(page) {
 const state={password:'admin',active:false,confirmed:false,expired:false,private:0,errors:[],
  voice:{tts:voice(),stt:voice(),language:'ru',voice:'eve',speed:100}}
 const session={csrf:'example-csrf',idle_seconds:1800,token_enabled:false}
 const auth=()=>{state.active=true;return session}
 page.on('pageerror',err=>state.errors.push(err.message))
 await page.route('**/*', async route=>{
  const req=route.request(),url=new URL(req.url()),headers=req.headers()
  const reply=(status,json={})=>route.fulfill({status,json,headers:{'Cache-Control':'no-store'}})
  const ok=json=>reply(200,json)
  try {
   assert.equal(url.origin,origin)
   assert.equal(url.search,'')
   assert(!headers.authorization)
   if(url.pathname==='/')return route.fulfill({contentType:'text/html',body:html})
   if(['/dashboard.js','/dashboard.css'].includes(url.pathname))return route.fulfill({
    contentType:url.pathname.endsWith('.css')?'text/css':'application/javascript',
    body:fs.readFileSync(path.join(__dirname,'../web',url.pathname.slice(1)),'utf8')})
   if(url.pathname==='/phrases.js')return route.fulfill({contentType:'application/javascript',
    body:fs.readFileSync(path.join(__dirname,'../web/phrases.js'),'utf8')})
   const api=url.pathname.slice('/api/v1/'.length)
   const data=req.postDataJSON()
   if(api==='owner/login'){
    if(state.loginGate)await state.loginGate
    if(data.login!=='admin'||data.password!==state.password)return reply(401)
    if(state.password==='admin')return ok({attempt:'only-for-this-tab',code:654321,expires_in:state.expired?1:60})
    return ok(auth())
   }
   if(api==='owner/pair/status'){
    assert.equal(headers['x-kubik-attempt'],'only-for-this-tab')
    return ok({confirmed:state.confirmed})
   }
   if(api==='owner/password'&&!state.active){
    assert(state.confirmed && headers['x-kubik-attempt']==='only-for-this-tab')
    state.password=data.password
    return ok(auth())
   }
   if(api!=='owner/session')state.private++
   if(!state.active)return reply(401)
   if(req.method()==='POST')assert.equal(headers['x-kubik-csrf'],session.csrf)
   if(api==='owner/phrases'){
    if(data?.action==='reply_cache'){if(data.clear)state.cleared=true;else state.keep=data.enabled}
    if(data?.action==='auth_audio')state.audio=data.enabled
    if(data?.action==='start'){assert.equal(data.mask,2);assert(data.confirm);state.generating=true}
    if(data?.action==='stop')state.generating=false
    if(data?.action==='play')state.played=data.slot
    if(data?.action==='wifi_loss')state.disconnected=data.confirm
    return ok({reply_cache:!!state.keep,auth_audio:!!state.audio,items:[{text:'A',state:'ready',notice:'Speech below 20'},{text:'B',state:'missing'}],language:'ru',
     model:'test',speed:100,voice:'eve',enabled:state.voice.tts.enabled,active:'sd',state:'ready',
     free_bytes:8000000,result:'idle',running:!!state.generating})
   }
   if(api==='owner/session')return ok(session)
   if(api==='owner/logout'){state.active=false;return ok({})}
   if(api==='owner/token'){
    if(data.password!==state.password)return reply(401)
    if(data.action==='regenerate'){
     assert.equal(data.confirm,true)
     if(state.failWrite)return reply(500)
     state.key='b'.repeat(64)
    }else if(data.action==='generate'){
     assert(!state.key)
     session.token_enabled=true
     state.key='a'.repeat(64)
    }else assert.equal(data.action,'reveal')
    return ok({token:state.key})
   }
   if(api==='owner/password'){
    if(data.current!==state.password)return reply(401)
    state.password=data.password
    session.csrf='next-csrf'
    return ok(session)
   }
   if(api==='voice'){if(data)state.voice=data;return ok(state.voice)}
   if(api==='storage')return ok({active:'ram',state:'not_detected',mode:'auto'})
   if(api==='status')return ok({volume:55,ui_volume:33,brightness:50,screen:'awake',heap:102400,battery_pct:86,wifi:state.online??true,rssi:state.rssi??-48})
   if(api==='voice/status')return ok({state:'idle',transcript:'private-transcript'})
   if(api==='agent/status')return ok({status:'idle',emotion:'happy',pending:0})
   throw Error('Unexpected endpoint '+api)
  } catch(e){state.errors.push(e.message);return reply(500)}
 })
 return state
}

async function signIn(page,value){
 await page.fill('#password',value)
 await page.click('#login button')
}
async function ready(page){
 await page.waitForSelector('#controls:not([hidden])')
 await page.waitForFunction(()=>document.querySelector('#state').textContent==='Connected')
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
}
async function privateCleared(page){
 await page.waitForSelector('#login:not([hidden])')
 assert(await page.isHidden('#controls'))
 assert(await page.evaluate(()=>!localStorage.length&&!sessionStorage.length))
 const content=await page.evaluate(()=>document.body.innerText+
  Array.from(document.querySelectorAll('input'),i=>i.value).join('|')+document.querySelector('#transcript').textContent)
 for(const secret of [password,'changed-pass','a'.repeat(64),'b'.repeat(64),'private-transcript','example-csrf','only-for-this-tab'])assert(!content.includes(secret))
 assert.equal(page.url(),origin+'/')
}
async function tab(page,id){
 await page.click('nav [aria-controls="'+id+'"]')
 assert(await page.isVisible('#'+id))
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
}
async function access(page,state){
 await tab(page,'account')
 await page.click('#access > summary')
 assert.equal(await page.textContent('#endpoint'),origin+'/mcp')
 assert(await page.isVisible('#generate') && !await page.isVisible('#reveal'))
 await page.fill('#verifyPass',password)
 await page.click('#generate')
 await page.waitForSelector('#reveal')
 assert.equal(await page.inputValue('#apiToken'),'')
 await page.fill('#verifyPass','incorrect')
 await page.click('#reveal')
 await page.waitForFunction(()=>document.querySelector('#feedback').textContent.includes('current password'))
 assert(!await page.inputValue('#apiToken'))
 await page.fill('#verifyPass',password)
 await page.click('#reveal')
 await page.waitForSelector('#copy')
 const old=await page.inputValue('#apiToken')
 assert(old.length===64 && old===state.key)
 await page.click('#copy')
 await page.waitForFunction(()=>document.querySelector('#feedback').textContent.includes('Token selected'))
 assert.equal(await page.evaluate(()=>document.querySelector('#apiToken').selectionEnd),64)
 await page.click('#hide')
 assert(!await page.inputValue('#apiToken'))
 for(const mode of ['cancel','failed','replace']){
  state.failWrite=mode==='failed'
  page.once('dialog',d=>mode==='cancel'?d.dismiss():d.accept())
  await page.fill('#verifyPass',password)
  await page.click('#regenerate')
  await page.waitForFunction(()=>!document.querySelector('#regenerate').disabled)
  if(mode==='replace')assert.notEqual(state.key,old)
  else assert.equal(state.key,old)
 }
 await page.click('#change > summary')
 await page.fill('#current',password)
 await page.fill('#next','changed-pass')
 await page.fill('#repeat','changed-pass')
 await page.click('#changePass button')
 await page.waitForFunction(()=>document.querySelector('#feedback').textContent.includes('Password changed'))
 await page.reload()
 await ready(page)
 await tab(page,'account')
 await page.click('#access > summary')
 await page.fill('#verifyPass','changed-pass')
 await page.click('#reveal')
 await page.waitForSelector('#copy')
 assert.equal(await page.inputValue('#apiToken'),state.key)
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
 await page.click('#access > summary')
 await page.waitForFunction(()=>!document.querySelector('#apiToken').value)
 await page.click('#access > summary')
 await page.fill('#verifyPass','changed-pass')
 await page.click('#reveal')
 await page.waitForSelector('#copy')
}

async function run(browser,width){
 const page=await browser.newPage({viewport:{width,height:830}})
 page.setDefaultTimeout(5000)
 const state=await mock(page)
 try{
  await page.goto(origin)
  assert.equal(await page.title(), 'Deskletto · Device settings')
  assert.equal(await page.locator('.brand').textContent(), 'Deskletto')
  assert.equal(await page.locator('#sample').inputValue(), 'Hello! This is an audio test.')
  state.expired=true
  await signIn(page,'admin')
  await page.waitForSelector('#pairing:not([hidden])')
  await privateCleared(page)
  state.expired=false
  await signIn(page,'admin')
  await page.waitForSelector('#pairing:not([hidden])')
  assert.equal(await page.textContent('#digits'),'654321')
  assert(await page.isHidden('#controls'))
  assert.equal(state.private,0)
  state.confirmed=true
  await page.fill('#newPass',password)
  await page.fill('#repeatPass',password)
  await page.click('#setup button')
  await ready(page)
  assert(await page.isVisible('#settings') && await page.isHidden('#diagnostics'))
  assert.equal(await page.textContent('#brightnessValue'),'20%')
  for(const [online,rssi,label] of [[true,0,'connected'],[false,0,'offline'],[true,-48,'strong']]){
   Object.assign(state,{online,rssi})
   await page.click('#refresh')
   await page.waitForFunction(value=>document.querySelector('#statsText').textContent.startsWith('Wi-Fi '+value),label)
  }
  await tab(page,'system')
  assert(await page.isVisible('#diagnostics') && await page.isHidden('#settings'))
  await tab(page,'media')
  await page.click('#phrases summary')
  const cache=label=>page.getByText('Agent speech cache: '+label,{exact:true})
  page.once('dialog',d=>d.accept())
  await cache('OFF').click()
  await cache('ON').click()
  await cache('OFF').waitFor()
  page.once('dialog',d=>d.accept())
  await page.getByText('Clear agent speech cache',{exact:true}).click()
  for(let i=0;i<50&&!state.cleared;i++)await page.waitForTimeout(20)
  assert(state.cleared)
  const start=page.getByText('Cache standard phrases',{exact:true})
  await start.waitFor()
  assert(!state.generating)
  const toggle=page.getByRole('switch',{name:/Sign-in error audio/})
  assert.equal(await toggle.getAttribute('aria-checked'),'false')
  await toggle.click()
  await page.waitForSelector('#cachePanel [role=switch][aria-checked=true]')
  assert(state.audio && (await toggle.innerText()).endsWith('ON'))
  assert((await page.innerText('#cachePanel')).includes('Wi-Fi lost · Speech below 20'))
  const play=page.getByText('Play cached phrase',{exact:true})
  assert(await play.last().isDisabled())
  await play.first().click()
  assert.equal(state.played,0)
  page.once('dialog',d=>d.dismiss())
  const test=page.getByText('Test Wi-Fi loss',{exact:true})
  await test.click()
  assert(!state.disconnected)
  page.once('dialog',d=>d.accept())
  await test.click()
  assert(state.disconnected)
  page.once('dialog',d=>{assert(d.message().includes('1 paid'));d.accept()})
  await start.click()
  await page.getByText('Stop',{exact:true}).click()
  await page.waitForFunction(()=>!document.querySelector('#cachePanel button').disabled)
  assert.equal(state.generating,false)
  await page.click('#phrases summary')
  await tab(page,'speech')
  assert(await page.isHidden('#sttKey'))
  await page.click('#sttConfig summary')
  assert(await page.isVisible('#sttKey'))
  await page.uncheck('#sttEnabled')
  await page.uncheck('#ttsEnabled')
  await page.click('#voice button')
  await page.waitForFunction(()=>document.querySelector('#feedback').textContent==='Voice settings saved.')
  assert(!state.voice.stt.enabled&&!state.voice.tts.enabled)
  await page.reload()
  await ready(page)
  await tab(page,'speech')
  assert(!await page.isChecked('#sttEnabled'))
  await access(page,state)
  await tab(page,'home')
  assert.equal(await page.inputValue('#apiToken'),'')
  await page.click('#lock')
  await privateCleared(page)
  assert(!state.active)
  for(const password of ['admin','changed-pass']){
   let release
   state.loginGate=new Promise(resolve=>{release=resolve})
   await signIn(page,password)
   const busy=page.locator('#login[aria-busy=true] button')
   assert(await busy.isDisabled())
   assert.equal(await busy.textContent(),'Signing in…')
   assert.equal(await busy.evaluate(b=>getComputedStyle(b,'::before').animationName),'spin')
   release()
   if(password==='admin')await page.waitForFunction(()=>document.querySelector('#feedback').textContent.includes('Check your login'))
   else await ready(page)
   await page.waitForSelector('#login[aria-busy=true]',{state:'detached'})
   assert.equal(await page.textContent('#login button'),'Sign in')
  }
  state.active=false
  await page.click('#refresh')
  await privateCleared(page)
  assert.deepEqual(state.errors,[])
  console.log('Owner web passed at '+width+'px')
 }catch(e){console.error(state.errors);throw e}finally{await page.close()}
}
async function main(){
 const browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH,args:['--disable-gpu']})
 try{for(const width of [360,760,1280])await run(browser,width)}finally{await browser.close()}
}
main().catch(e=>{console.error(e);process.exitCode=1})
