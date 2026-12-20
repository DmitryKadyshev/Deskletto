(()=>{
 const root=el('phrases'),panel=el('cachePanel')
 let timer,busy=false,selection=4095
 const button=(label,fn,disabled)=>{
  const b=document.createElement('button')
  b.textContent=label;b.disabled=disabled;b.onclick=fn;panel.append(b);return b
 }
 function render(data){
  panel.replaceChildren()
  const {items,running,model,voice,language,speed,active,free_bytes,result}=data
  const diagnostic=data.diagnostic||'idle'
  const testing=['playing','disconnecting'].includes(diagnostic)
  const ready=items.filter(x=>x.state==='ready').length
  const usable=active==='sd'&&free_bytes>=6808576
  const why=!usable?'Check card, storage mode and free space.':!data.enabled?'Enable and configure TTS.':''
  const info=document.createElement('p')
  info.textContent=language+' · '+model+' · '+voice+' · '+speed+'% · '+data.state+
   ' · '+Math.floor(free_bytes/1048576)+' MiB free · '+ready+'/'+items.length+' ready · '+result+' '+why
  for(const name of ["missing","outdated","corrupt"])info.textContent+=" · "+items.filter(x=>x.state===name).length+" "+name
  panel.append(info)
  const status=document.createElement('p')
  status.textContent=diagnostic==='disconnecting'?
   'Deskletto will disconnect for 30 seconds. Wait for Wi-Fi to return, then reopen this section.':
   'Local test: '+diagnostic
  panel.append(status)
  button('Test Wi-Fi loss',()=>{
   if(confirm('Disconnect only Deskletto from Wi-Fi for 30 seconds? MCP and this page will be unavailable. Keep Home open.'))
    update({action:'wifi_loss',confirm:true})
  },running||testing)
  const toggle=document.createElement('button')
  toggle.type='button'
  toggle.setAttribute('role','switch')
  toggle.setAttribute('aria-checked',String(!!data.auth_audio))
  toggle.textContent='Sign-in error audio: '+(data.auth_audio?'ON':'OFF')
  toggle.className=data.auth_audio?'':'secondary'
  toggle.disabled=running
  toggle.onclick=()=>update({action:'auth_audio',enabled:!data.auth_audio})
  panel.append(toggle)
  const heading=document.createElement('h3')
  heading.textContent='Agent speech'
  panel.append(heading)
  const privacy=document.createElement('p')
  privacy.textContent='Agent speech cache stores private audio on microSD. Up to 16 recordings, 7 days since last use with a synced clock. Turning it off keeps existing files.'
  panel.append(privacy)
  button('Agent speech cache: '+(data.reply_cache?'ON':'OFF'),()=>{
   if(data.reply_cache||confirm('Save spoken agent messages on the removable card?'))
    update({action:'reply_cache',enabled:!data.reply_cache})
  },running)
  button('Clear agent speech cache',()=>{
   if(confirm('Delete cached agent audio from this card?'))update({action:'reply_cache',clear:true})
  },running||!data.mounted&&active!=='sd')
  const listTitle=document.createElement('h3')
  listTitle.textContent='Offline recordings'
  panel.append(listTitle)
  const names=['Wi-Fi lost','Wi-Fi restored','Token','Password','Empty speech','Recognition']
  items.forEach(({notice},i)=>{
   if(!notice)return
   const line=document.createElement('p')
   line.textContent=names[i/2]+' · '+notice
   panel.append(line)
  })
  items.forEach(({text,state},i)=>{
   const label=document.createElement('label'),check=document.createElement('input')
   check.type='checkbox';check.checked=!!(selection&(1<<i));check.style.width='auto'
   check.disabled=running
   check.onchange=()=>{selection^=1<<i}
   const row=document.createElement('div')
   row.className='recording'
   label.append(check,' '+text+' · '+state)
   const play=button('Play cached phrase',()=>update({action:'play',slot:i}),running||testing||active!=='sd'||!data.enabled||!['ready','unchecked'].includes(state))
   row.append(label,play);panel.append(row)
  })
  function launch(action){
   let mask=0,count=0
   items.forEach(({state},i)=>{
    if((selection&(1<<i))&&(action==='rebuild'||state!=='ready')){mask|=1<<i;count++}
   })
   if(!count){info.textContent='No selected phrases need generation.';return}
   if(confirm('Up to '+count+' paid TTS requests using '+voice+' ('+model+'). Continue?'))
    update({action,mask,confirm:true})
  }
  button('Check recordings',()=>update({action:'scan'}),running||active!=='sd')
  button('Cache standard phrases',()=>launch('start'),running||!!why)
  button('Rebuild selected',()=>launch('rebuild'),running||!!why)
  button('Stop',()=>update({action:'stop'}),!running)
  if(testing)panel.querySelectorAll('button,input').forEach(el=>el.disabled=true)
  if(diagnostic==='disconnecting')timer=setTimeout(()=>update(),40000)
  if(running||diagnostic==='playing')timer=setTimeout(()=>update(),1500)
 }
 async function update(data){
  if(busy||!csrf||!root.open)return
  busy=true;clearTimeout(timer)
  const rev=revision
  try{
   const status=await request('owner/phrases',data)
   if(root.open&&rev===revision)render(status)
  }catch(e){if(rev===revision)panel.textContent=e.message}
  finally{busy=false}
 }
 root.ontoggle=()=>{clearTimeout(timer);if(root.open)update()}
})()
