const el=id=>document.getElementById(id)
let csrf='',attempt='',idleTimer,pairTimer,activity=0,revision=0
function navigate(id){
 for(const button of document.querySelectorAll('nav button')){
  const target=button.getAttribute('aria-controls')
  el(target).hidden=target!==id
  button.setAttribute('aria-pressed',String(target===id))
 }
 if(id!=='account'){hideToken();el('access').open=false;el('changePass').reset()}
 if(id!=='media')el('phrases').open=false
 el('feedback').textContent=''
}
for(const button of document.querySelectorAll('nav button'))button.onclick=()=>navigate(button.getAttribute('aria-controls'))
const fields={brightness:'Brightness',volume:'Speech volume',ui_volume:'Interface volume'}
for(const [id,title] of Object.entries(fields)){
 el('sliders').insertAdjacentHTML('beforeend',`<label for="${id}">${title}<output id="${id}Value"></output></label><input id="${id}" type="range" min="${id==='brightness'?10:0}" max="${id==='brightness'?255:100}">`)
 el(id).oninput=()=>el(id+'Value').value=Math.round(el(id).value*100/el(id).max)+'%'
}
let hideTimer,accessRev=0
function hideToken(){
 clearTimeout(hideTimer);accessRev++;el('apiToken').value='';el('verifyPass').value=''
 el('hide').hidden=el('copy').hidden=true
}
function availability(on){
 el('generate').hidden=on;el('reveal').hidden=el('regenerate').hidden=!on
 el('apiToken').placeholder=on?'••••••••••••••••':'No token yet'
}
function lock(){
 el('lock').hidden=true;navigate('home');el('signal').hidden=true;el('signal').title=''
 el("phrases").open=false;el("cachePanel").replaceChildren()
 hideToken();el('access').open=el('change').open=false
 revision++;clearTimeout(idleTimer);clearTimeout(pairTimer);disconnect();saved=null
 for(const form of document.forms)form.reset()
 el('sample').value=el('sample').defaultValue
 for(const id of ['testState','voiceState','transcript','agent','memory','updated','diag','history',
   'digits','countdown','endpoint','statsText','sdInfo','sttMode','ttsMode'])el(id).textContent=''
 csrf='';attempt='';el('controls').hidden=el('setup').hidden=el('pairing').hidden=true
 el('login').hidden=false;el('state').textContent='Locked';el('feedback').textContent=''
}
function expire(){
 lock();el('feedback').textContent='Session ended. Please sign in again.'
}
function session(info){
 csrf=info.csrf;activity=Date.now();availability(info.token_enabled)
 clearTimeout(idleTimer);idleTimer=setTimeout(expire,info.idle_seconds*1000)
}
async function request(path,data,method=data?'POST':'GET'){
 const rev=revision,headers={}
 if(method==='POST'&&csrf)headers['X-Kubik-CSRF']=csrf
 if(attempt)headers['X-Kubik-Attempt']=attempt
 if(data)headers['Content-Type']='application/json'
 const r=await fetch('/api/v1/'+path,{method,headers,cache:'no-store',body:JSON.stringify(data),
  signal:AbortSignal.timeout(path.startsWith('owner/')?60000:6000)})
 if(rev!==revision)throw Error('Session closed.')
 if(!r.ok)await requestError(path,r.status)
 const result=await r.json()
 if(rev!==revision)throw Error('Session closed.')
 return result
}
async function requestError(path,status){
 if(status===401){
  if(path==='owner/login')throw Error('Check your login and password.')
  if(csrf&&['owner/password','owner/token'].includes(path)){
   await request('owner/session')
   throw Error('Check your current password.')
  }
  lock();throw Error('Please sign in again.')
 }
 if(status===403&&csrf){lock();throw Error('Session changed. Please sign in again.')}
 if(status===429)throw Error('Too many attempts. Wait a moment and try again.')
 if(status===409)await conflict(path)
 throw Error('Request failed ('+status+'). Refresh and try again.')
}
async function conflict(path){
 if(path==='owner/phrases')throw Error('Busy. Finish the current task and reopen Standard phrases.')
 if(path==='owner/login')throw Error('Pairing in progress. Press BOOT on Deskletto to cancel it.')
 if(path==='owner/token'){
  availability((await request('owner/session')).token_enabled)
  throw Error('Token unavailable. Tokens issued over USB after pairing require regeneration for viewing.')
 }
 throw Error('Device busy or unavailable. Check the screen, provider and volume.')
}
async function signedIn(info){
 clearTimeout(pairTimer);attempt='';el('setup').reset();el('setup').hidden=true
 el('lock').hidden=false;session(info);el('login').hidden=true;el('controls').hidden=false
 showVoice(await request('voice'));await refresh()
}
function passwordValue(id,repeat){
 const value=el(id).value,n=new TextEncoder().encode(value).length
 if(n<8||n>128)throw Error('Use 8–128 UTF-8 bytes.')
 if(value!==el(repeat).value)throw Error('Passwords do not match.')
 return value
}
async function waitForKey(info){
 const rev=revision,end=Date.now()+info.expires_in*1000
 attempt=info.attempt;el('login').hidden=true;el('pairing').hidden=false
 el('digits').textContent=info.code
 pairTimer=setTimeout(()=>{
  lock();el('feedback').textContent='Pairing expired. Please start again.'
 },info.expires_in*1000)
 while(rev===revision){
  el('countdown').textContent=Math.ceil((end-Date.now())/1000)+' seconds left'
  await new Promise(resolve=>setTimeout(resolve,1000))
  if(rev!==revision)return
  let pair
  try{pair=await request('owner/pair/status')}
  catch(e){if(rev!==revision)return;lock();throw Error('Pairing ended. Please start again.')}
  if(pair.confirmed){
   el('pairing').hidden=true;el('digits').textContent=''
   el('setup').hidden=false;el('newPass').focus();return
  }
 }
}
async function renew(){
 if(!csrf||Date.now()-activity<60000)return
 activity=Date.now()
 try{session(await request('owner/session',undefined,'POST'))}catch(e){if(csrf)expire()}
}
for(const type of ['pointerdown','keydown'])addEventListener(type,renew)
async function refresh(){
 const s=await request('status')
 for(const id in fields){el(id).value=s[id];el(id).oninput()}
 const signal=s.wifi&&Number.isFinite(s.rssi)&&s.rssi<0?`${s.rssi} dBm`:'Unavailable'
 el('statsText').textContent=`Wi-Fi ${!s.wifi?'offline':signal==='Unavailable'?'connected':s.rssi>=-67?'strong':s.rssi>=-80?'fair':'weak'} · Battery ${s.battery_pct}% · ${s.screen}`
 const bars=el('signal');bars.hidden=false
 const lvl=signal==='Unavailable'?0:s.rssi>=-67?4:s.rssi>=-70?3:s.rssi>=-85?2:1
 bars.style.setProperty('--barc',lvl>=4?'#096757':lvl===3?'#986100':'#bb4132')
 bars.title=`Wi-Fi signal: ${signal} (${lvl} of 4)`
 ;[...bars.children].forEach((b,i)=>b.className=i<lvl?'on':'')
 el('endpoint').textContent=location.origin+'/mcp'
 await storageInfo()
 await diagnostics(s)
 el('state').textContent='Connected';el('controls').hidden=false;el('login').hidden=true
}
async function storageInfo(s){
 s=s||await request('storage')
 const detail=s.mounted?((s.free_bytes/2**30).toFixed(1)+' of '+(s.capacity_bytes/2**30).toFixed(1)+' GiB free · '+s.filesystem+'\n'):''
 const state=({not_detected:'Not detected',unmounted:'Unmounted',ready:'Ready',busy:'Busy',full:'Low space',error:'Unavailable'})[s.state]||s.state
 const source=s.active==='sd'?'Audio uses the card.':'Audio uses internal memory.'
 el('sdInfo').textContent='microSD · '+state+'\n'+detail+source+(s.last_error?'\nLast error · '+s.last_error:'')
 el('sdMode').value=s.mode
 return s
}
async function storageAction(action,data={}){
 let s=await request('storage/'+action,data)
 for(let i=0;s.busy&&i<40;i++){
  await new Promise(resolve=>setTimeout(resolve,300))
  s=await request('storage')
 }
 await storageInfo(s)
 return s.busy?'Still busy. Refresh to check.':s.last_error?'Storage: '+s.last_error:'Storage updated.'
}
bind('sdRefresh',async()=>{await storageInfo()})
bind('sdSave',()=>storageAction('settings',{mode:el('sdMode').value}))
for(const action of ['test','rescan','unmount','cleanup'])bind(action,()=>storageAction(action))
function bind(id,action){
 const target=el(id)
 target.addEventListener(target.tagName==='FORM'?'submit':'click',async e=>{
  e.preventDefault()
  if(target.getAttribute('aria-busy')==='true')return
  const login=id==='login'?target.querySelector('button'):null
  if(login){target.setAttribute('aria-busy','true');login.textContent='Signing in…'}
  const buttons=document.querySelectorAll('button:enabled')
  buttons.forEach(b=>b.disabled=true)
  el('feedback').textContent=''
  try{const message=await action();if(message)el('feedback').textContent=message}catch(err){el('feedback').textContent=err.message}
  finally{if(login){target.removeAttribute('aria-busy');login.textContent='Sign in'}buttons.forEach(b=>b.disabled=false);updateVoiceTests()}
 })
}
bind('login',async()=>{
 const password=el('password').value;el('password').value=''
 const info=await request('owner/login',{login:el('username').value,password})
 if(info.attempt)return waitForKey(info)
 await signedIn(info)
})
bind('setup',async()=>{
 const password=passwordValue('newPass','repeatPass')
 el('setup').reset();clearTimeout(pairTimer)
 let info
 try{info=await request('owner/password',{password})}
 catch(e){lock();throw Error('Setup did not finish. Please sign in again.')}
 await signedIn(info)
})
bind('lock',async()=>{
 try{await request('owner/logout',undefined,'POST')}finally{lock()}
})
bind('hide',hideToken)
el('access').ontoggle=()=>{if(!el('access').open){hideToken();el('changePass').reset()}}
document.addEventListener('visibilitychange',()=>{if(document.hidden){hideToken();el('changePass').reset()}})
for(const action of ['generate','reveal','regenerate'])bind(action,async()=>{
 const password=el('verifyPass').value
 hideToken()
 if(!password)throw Error('Confirm your owner password first.')
 const replace=action==='regenerate',version=accessRev
 if(replace&&!confirm('Replace the token? Existing agents will disconnect. Update every client with the new token.'))return
 const result=await request('owner/token',{action,password,...(replace?{confirm:true}:{})})
 availability(true)
 if(action!=='reveal')return 'Token saved. Confirm your password and choose Show to copy it.'
 if(version!==accessRev||document.hidden||!el('access').open)return
 el('apiToken').value=result.token;el('hide').hidden=el('copy').hidden=false
 hideTimer=setTimeout(hideToken,30000)
})
bind('copy',async()=>{
 const field=el('apiToken')
 if(!field.value||document.hidden)return
 try{await navigator.clipboard.writeText(field.value);return 'Token copied.'}
 catch{field.focus();field.select();return 'Token selected. Use your browser’s Copy command.'}
})
bind('changePass',async()=>{
 hideToken()
 const current=el('current').value,password=passwordValue('next','repeat')
 el('changePass').reset()
 if(current===password)throw Error('Choose a different password.')
 session(await request('owner/password',{current,password}))
 el('change').open=false;disconnect()
 return 'Password changed. Your agent token is unchanged.'
})
bind('refresh',refresh)
bind('settings',async()=>{
 const values=Object.fromEntries(Object.keys(fields).map(k=>[k,+el(k).value]))
 await request('settings',values);await refresh();return 'Settings applied.'
})
bind('wink',async()=>{await request('animate',{id:'web-'+Date.now(),animation:'wink',duration_ms:1500});return 'Wink queued. The screen must be awake.'})
for(const state of ['wake','sleep'])bind(state,async()=>{await request('screen',{state});return 'Screen command queued. Refresh to check.'})
const openai='https://api.openai.com/v1'
const kinds=['stt','tts']
let subscription, saved
for(const k of kinds){
 const title=k==='stt'?'Speech recognition · STT':'Speech synthesis · TTS'
 el('providers').insertAdjacentHTML('beforeend',`<div><h3>${title}</h3>
 <label class="remove"><input type="checkbox" id="${k}Enabled">Enable ${k.toUpperCase()}</label>
 <small id="${k}Mode"></small>
 <details id="${k}Config"><summary>Provider settings</summary>
 <label for="${k}Provider">Provider</label><select id="${k}Provider">
 <option value="off">Not configured</option><option value="openai">OpenAI</option><option value="custom">OpenAI-compatible</option></select>
 <label for="${k}Base">Base URL</label><input id="${k}Base" type="url" maxlength="128" placeholder="http://server:8000/v1">
 <label for="${k}Model">Model</label><input id="${k}Model" required maxlength="64">
 <label for="${k}Key">API key</label><input id="${k}Key" type="password" maxlength="256" autocomplete="new-password">
 <label class="remove"><input type="checkbox" id="${k}Clear">Remove saved key</label></details></div>`)
 el(k+'Enabled').onchange=()=>{if(el(k+'Enabled').checked&&!el(k+'Base').value)el(k+'Config').open=true;updateVoiceTests()}
 el(k+'Provider').onchange=()=>{
  const mode=el(k+'Provider').value, base=el(k+'Base')
  base.readOnly=mode!=='custom';base.required=mode==='custom'
  base.value=mode==='openai'?openai:mode==='off'?'':saved[k].base===openai?'':saved[k].base
  el(k+'Key').value=''
 }
}
el('voice').addEventListener('invalid',e=>{
 const section=e.target.closest('details')
 if(section)section.open=true
},true)
function updateVoiceTests(){
 if(!saved)return
 for(const k of kinds){
  const v=saved[k]
  el(k+'Test').disabled=!v.enabled||!v.base
  el(k+'Mode').textContent=el(k+'Enabled').checked!==v.enabled?'Save to apply':!v.enabled?(k==='tts'?'Off · Text only':'Off · Recording disabled'):
   v.base?'Enabled':'Provider required'
 }
}
function showVoice(config){
 saved=config
 for(const k of kinds){
  const v=config[k]
  el(k+'Enabled').checked=v.enabled
  el(k+'Config').open=!v.base&&v.enabled
  el(k+'Provider').value=!v.base?'off':v.base===openai?'openai':'custom'
  el(k+'Provider').onchange()
  el(k+'Model').value=v.model
  el(k+'Key').placeholder=v.has_key?'Saved · hidden':'Not set'
  el(k+'Clear').checked=false
 }
 el('speaker').value=config.voice;el('language').value=config.language;el('speed').value=config.speed/100
}
bind('voice',async()=>{
 const v={voice:el('speaker').value,language:el('language').value,speed:Math.round(el('speed').value*100)}
 for(const k of kinds){
  const value=el(k+'Key').value, clear=el(k+'Clear').checked
  const p=v[k]={enabled:el(k+'Enabled').checked,base:el(k+'Base').value.replace(/\/+$/,''),model:el(k+'Model').value}
  if(clear && value)throw Error('Choose a new key or removal.')
  if(clear || value)p.key=value
  if(saved[k].has_key && p.base!==saved[k].base && !('key' in p))throw Error('Enter a new key or select Remove saved key.')
 }
 showVoice(await request('voice',v))
 return 'Voice settings saved.'
})
function displaySystem(s){
 const mins=Math.floor(s.uptime_ms/60000),k=n=>Math.round(n/1024)+' KiB'
 el('memory').textContent=[
  'Wi-Fi · '+(s.wifi&&s.rssi?s.rssi+' dBm':'Unavailable'),
  'Uptime · '+Math.floor(mins/60)+' h '+mins%60+' min',
  'Free heap · '+k(s.heap)+'  /  low '+k(s.heap_min),
  'Largest internal block · '+k(s.largest)
 ].join('\n')
 el('updated').textContent='System snapshot · '+new Date().toLocaleTimeString()
}
let expiry
async function agentStatus(){
 const a=await request('agent/status')
 if(!csrf)return
 el('agent').textContent='Agent · '+a.status+' · '+a.emotion+(a.progress>=0?' · '+a.progress+'%':'')+
  (a.text?'\n'+a.text:'')+'\nVoice inbox · '+a.pending+(a.speech_active?' · Speech active':'')
 clearTimeout(expiry)
 if(subscription&&a.status==='completed'&&!a.speech_active)
  expiry=setTimeout(()=>agentStatus().catch(()=>{}),3200)
}
async function diagnostics(s){
 displaySystem(s||await request('status'))
 await agentStatus()
 await voiceStatus()
}
function playbackDetails(rows,d){
 if(d.stage==='read'&&!d.file_bytes&&!d.first_ms)rows.push('No audio received.')
 rows.push(d.storage.toUpperCase()+' · '+d.playback_mode+' · First audio '+d.first_ms+' ms')
 if(d.storage==='sd')rows.push('Download '+d.download_ms+' ms · '+d.file_bytes+' bytes')
 if(d.fallback)rows.push('Fallback · '+d.fallback)
 rows.push('Played '+d.played_ms+' ms · Gaps '+d.gaps+' ('+d.gap_ms+' ms)')
}
function voiceDetails(s){
 const d=s.diag
 if(!d)return ({displaying:'Displaying text · TTS off',displayed:'Text displayed · No audio',stt_disabled:'STT disabled'})[s.state]||s.state+' · No completed transfer data'
 const rows=[(d.playback_mode?'TTS':'STT')+' · '+s.state+' · '+d.stage]
 if(d.capture_end)rows.push(d.storage.toUpperCase()+' · '+d.capture_ms+' ms · '+d.capture_end)
 else if(d.stage==='deadline')rows.push('Time limit reached.')
 if(d.stage!=='cache_hit')rows.push('HTTP '+(d.http||'no response')+' · Retries '+d.retries+' · Total '+d.total_ms+' ms')
 if(d.tls||d.errno)rows.push('TLS '+d.tls+' · Socket '+d.errno)
 if(d.playback_mode)playbackDetails(rows,d)
 return rows.join('\n')
}
function logEvent(type){
 const log=el('history'),row=document.createElement('li')
 row.textContent=new Date().toLocaleTimeString()+' · '+type
 log.prepend(row)
 if(log.children.length>20)log.lastElementChild.remove()
}
bind('snapshot',()=>diagnostics())
for(const [id,list] of Object.entries({
 mood:'neutral happy joy love sad angry surprised confused sleepy thinking wink shy proud dizzy',
 motion:'none wink yawn look roll sneeze hiccup puff smile'
}))for(const name of list.split(' '))el(id).add(new Option(name,name))
bind('preview',async()=>{
 await request('animate',{id:'web-'+Date.now(),emotion:el('mood').value,animation:el('motion').value,duration_ms:2500,ttl_ms:5000})
 return 'Preview queued. The screen must be awake.'
})
bind('restart',async()=>{
 if(!confirm('Restart Deskletto? Connections will close. Saved settings will be kept.'))return
 await request('reboot',{confirm:true})
 lock()
 return 'Restart requested. Reconnect after Deskletto joins Wi-Fi.'
})
async function voiceStatus(){
 const s=await request('voice/status')
 if(!csrf)return
 el('diag').textContent=voiceDetails(s)
 el('voiceState').textContent=s.state
 el('transcript').textContent=s.transcript
 el('testState').textContent=s.state+(s.transcript?' · '+s.transcript:'')
}
function disconnect(){
 clearTimeout(expiry);subscription?.abort();subscription=null
 el('listen').textContent='Subscribe';el('event').textContent='Disconnected'
}
async function receive(reader,controller){
 const decode=new TextDecoder()
 let pending=''
 try{
  while(subscription===controller){
   const {value,done}=await reader.read()
   if(done)break
   pending+=decode.decode(value,{stream:true})
   const chunks=pending.split('\n\n');pending=chunks.pop()
   for(const chunk of chunks){
    if(!chunk.startsWith('event: '))continue
    const [event,data]=chunk.split('\n')
    const message=JSON.parse(data.slice(6))
    el('event').textContent=message.type||'Connected'
    if(subscription!==controller)return
    logEvent(message.type||'connected')
    if(event==='event: voice')await voiceStatus()
    if(['event: agent','event: voice','event: voice_input','event: ready'].includes(event))await agentStatus()
   }
  }
 }catch{}finally{if(subscription===controller)disconnect()}
}
async function connect(){
 if(subscription)return
 const controller=subscription=new AbortController()
 const timer=setTimeout(()=>controller.abort(),6000)
 try{
  const r=await fetch('/api/v1/events/stream',{cache:'no-store',signal:controller.signal})
  if(r.status===401)expire()
  if(!r.ok)throw Error('Event stream unavailable. Close another subscription and retry.')
  el('listen').textContent='Disconnect'
  receive(r.body.getReader(),controller)
 }catch(e){disconnect();throw e}finally{clearTimeout(timer)}
}
bind('listen',()=>subscription?disconnect():connect())
bind('checkVoice',voiceStatus)
bind('sttTest',async()=>{
 if(!saved.stt.enabled||!saved.stt.base)throw Error('Save an STT provider first.')
 await connect()
 await request('screen',{state:'wake'})
 el('testState').textContent='Hold KEY on Deskletto and speak. Release to transcribe.'
})
bind('ttsTest',async()=>{
 if(!saved.tts.enabled||!saved.tts.base)throw Error('Save a TTS provider first.')
 await connect()
 await request('say',{text:el('sample').value})
 return 'Speech requested.'
})
addEventListener('pagehide',lock)
async function restore(){
 const login=el('login')
 login.hidden=true
 try{await signedIn(await request('owner/session'))}
 catch(e){if(!csrf)login.hidden=false;else el('feedback').textContent=e.message}
}
addEventListener('pageshow',restore)
