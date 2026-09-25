'use strict';
(() => {
  const root=document.getElementById('cyclops-v2');
  const q=s=>root.querySelector(s);
  const qa=s=>Array.from(root.querySelectorAll(s));
  let snapshot=null, images={}, jobRunning=false, jobAction=null, receivedAt=0, populationEdited=false;
  const request=(action,value)=>window.webkit.messageHandlers.cyclops.postMessage(JSON.stringify({action,value}));
  const text=(el,value)=>{if(el)el.textContent=value==null?'Unavailable':String(value);};
  const field=(name,value)=>qa('[data-field="'+name+'"]').forEach(e=>text(e,value));
  const notice=message=>{text(q('#v-feedback'),message);q('#v-feedback').classList.toggle('is-connected',message==='Connected to your local installation');};
  function page(name){
    qa('[data-pane]').forEach(e=>e.hidden=e.dataset.pane!==name);
    qa('[data-tab]').forEach(e=>e.setAttribute('aria-pressed',String(e.dataset.tab===name)));
    if(name==='play')request('refresh');
  }
  qa('[data-tab],[data-go]').forEach(e=>e.addEventListener('click',()=>page(e.dataset.tab||e.dataset.go)));
  qa('[data-native]').forEach(e=>e.addEventListener('click',()=>request(e.dataset.native)));
  qa('[data-operation]').forEach(e=>e.addEventListener('click',()=>request('operation',e.dataset.operation)));
  q('#hq-gear').addEventListener('click',()=>request('guild-action',{action:'gear'}));
  q('#hq-assemble').addEventListener('click',()=>{const id=q('#hq-roster-select').value;request('guild-action',id==='canonical'?{action:'canonical'}:{action:'assemble',payload:{id:Number(id)}});});
  q('#hq-check').addEventListener('click',()=>request('guild-action',{action:'resolve',payload:{id:Number(q('#hq-roster-select').value)}}));
  q('#hq-roster-select').addEventListener('change',renderButtons);
  qa('[data-image]').forEach(e=>e.addEventListener('click',()=>request('image',e.dataset.image)));
  q('#v-image-button').addEventListener('click',()=>request('image','guild'));
  q('#v-roster').addEventListener('click',()=>q('#v-roster-info').hidden=!q('#v-roster-info').hidden);
  q('#account-select').addEventListener('change',e=>{if(e.target.value){q('#character-select').disabled=true;request('account',Number(e.target.value));}});
  q('#character-select').addEventListener('change',e=>{if(e.target.value)request('character',Number(e.target.value));});
  q('#v-play').addEventListener('click',()=>request('operation','play'));
  q('#start-server').addEventListener('click',()=>request('operation','start'));
  q('#stop-server').addEventListener('click',()=>request('operation','stop'));
  const target=q('#bot-target');
  target.addEventListener('input',()=>populationEdited=true);
  q('#bot-less').addEventListener('click',()=>{target.value=Math.max(0,Number(target.value)-25);populationEdited=true;});
  q('#bot-more').addEventListener('click',()=>{target.value=Math.min(5000,Number(target.value)+25);populationEdited=true;});
  q('#bot-apply').addEventListener('click',()=>{const value=Number(target.value);if(Number.isInteger(value)&&value>=0&&value<=5000){request('population',value);populationEdited=false;}else notice('Use a whole number from 0 to 5000.');});
  function renderImages(){
    const c=snapshot?.game?.character;
    [['player',c?.guid],['guild',c?.guild_id]].forEach(([kind,id])=>{
      const src=images[kind+':'+id];const image=q('#r-'+kind+'-image');
      if(src){image.src=src;image.hidden=false;}else{image.hidden=true;image.removeAttribute('src');}
      if(kind==='guild')q('#v-guild-image').src=src||'assets/eye.png';
    });
  }
  function renderClient(client){
    if(snapshot)snapshot.client=client;
    text(q('#addon-message'),client.error||client.addons.length+' addons found · enabled state is managed inside WoW');
    const list=q('#addon-list');list.replaceChildren();
    for(const addon of client.addons||[]){
      const row=document.createElement('div');row.className='r-addon-entry';
      const title=document.createElement('h3');title.textContent=addon.name;
      const detail=document.createElement('small');detail.textContent='Version '+addon.version+' · '+addon.folder+' · Interface '+addon.interface;
      const notes=document.createElement('p');notes.textContent=addon.notes;
      row.append(title,detail,notes);list.append(row);
    }
    const patch=client.patch||{};
    const status={not_checked:'Not checked',present:'Found · release not verified',missing:'Not found in client Data folder',verified:'Verified against your release checksum',mismatch:'Checksum mismatch · review the patch file',ambiguous:'Multiple Patch-Z files found'};
    text(q('#patch-status'),status[patch.status]||'Unavailable');
    text(q('#patch-digest'),patch.sha256?'SHA-256: '+patch.sha256:'');
    renderButtons();
  }
  function renderServices(connected){
    const services=snapshot?.services||{};
    const labels={active:'Running',inactive:'Stopped',activating:'Starting',deactivating:'Stopping',failed:'Failed',unknown:'Unavailable'};
    const tones={active:'good',activating:'loading',deactivating:'loading',failed:'bad'};
    for(const key of ['mysql','auth','world']){
      const item=services[key]||{},card=q('#service-'+key);
      const status=connected?(item.state||'unknown'):'unknown';
      card.dataset.tone=tones[status]||'muted';
      let label=labels[status]||'Unavailable';
      if(key==='world'&&status==='active'&&snapshot?.lifecycle?.state!=='READY'){label='Running · awaiting ready';card.dataset.tone='loading';}
      text(card.querySelector('[data-service-state]'),label);
      const details=[];
      if(connected){
        if(item.pid)details.push('PID '+item.pid);
        if(item.version)details.push('MySQL '+item.version);
        if(item.port)details.push('TCP '+item.port);
        if(item.boot==='enabled'||item.boot==='enabled-runtime')details.push('Enabled at boot');
        else if(item.boot==='disabled')details.push('Manual start');
      }
      text(card.querySelector('[data-service-detail]'),details.join(' · ')||'Status unavailable');
    }
    const bots=q('#service-bots'),pop=snapshot?.population||{},ready=connected&&snapshot?.lifecycle?.state==='READY';
    const fresh=ready&&pop.current!=null&&pop.report_age!=null&&pop.report_age<30;
    bots.dataset.tone=fresh?'good':ready?'loading':'muted';
    text(bots.querySelector('[data-service-state]'),!connected?'Unavailable':fresh?'Active':ready?'Awaiting report':'Waiting');
    text(bots.querySelector('[data-service-detail]'),!connected?'Status unavailable':!ready?'Worldserver is not ready':(fresh?pop.current+' reported online':'No recent population report')+(pop.target!=null?' · target '+pop.target:''));
    text(q('#service-updated'),connected?'Live · updated '+Math.floor((Date.now()-receivedAt)/1000)+'s ago':'Live status unavailable');
  }
  function renderHeadquarters(){
    const h=snapshot?.headquarters||{},roster=q('#guild-roster-table tbody');roster.replaceChildren();
    const roles={MainTank:'◆ Main Tank',Tank:'Tank',Healer:'Healer',RangedDamage:'Ranged damage',MeleeDamage:'Melee damage'};
    for(const member of h.members||[]){
      const tr=document.createElement('tr');tr.dataset.role=member.role;
      for(const value of [member.name,member.class_name||member.class,roles[member.role]||member.role,member.level,'Stage '+member.gear_stage,(member.online?'Online':'Offline')+' · '+(['Active','Bench','Veteran'][Number(member.state)]||'Unknown')]){const td=document.createElement('td');td.textContent=String(value);tr.append(td);}
      const td=document.createElement('td'),edit=document.createElement('button');edit.className='hq-text';edit.textContent='✎';edit.title='Rename '+member.name;edit.setAttribute('aria-label',edit.title);edit.dataset.hqAction='';edit.addEventListener('click',()=>request('guild-rename-member',member.guid));td.append(edit);tr.append(td);roster.append(tr);
    }
    if(!h.members?.length){const tr=document.createElement('tr'),td=document.createElement('td');td.colSpan=7;td.textContent=h.error||'Canonical roster unavailable.';tr.append(td);roster.append(tr);}
    const selector=q('#hq-roster-select'),selected=selector.value,owner=String(h.owner||'');
    selector.replaceChildren(new Option('Canonical Progression Roster','canonical'));
    const group=document.createElement('optgroup');group.label='Custom Rosters';
    const list=q('#hq-custom-list');list.replaceChildren();
    const classes={1:'Warrior',2:'Paladin',3:'Hunter',4:'Rogue',5:'Priest',6:'Death Knight',7:'Shaman',8:'Mage',9:'Warlock',11:'Druid'};
    for(const formation of h.formations||[]){
      group.append(new Option(formation.name+' · '+formation.size+' players',String(formation.id)));
      const row=document.createElement('div');row.className='hq-formation';const info=document.createElement('div'),name=document.createElement('strong'),detail=document.createElement('small'),choose=document.createElement('button');
      name.textContent=formation.name;detail.textContent=(formation.composition||[]).map(slot=>slot.count+' '+(classes[Number(slot.class)]||'Unknown class')+(slot.role==='any'?'':' / '+slot.role)).join(' · ')+' — '+(formation.source==='guild'?'Progression guild members':'Eligible online world Playerbots');info.append(name,detail);
      choose.className='v-btn';choose.textContent='Select';choose.disabled=jobRunning;choose.addEventListener('click',()=>{selector.value=String(formation.id);renderButtons();});row.append(info,choose);list.append(row);
    }
    if(group.children.length)selector.append(group);
    if(selector.dataset.owner===owner&&Array.from(selector.options).some(o=>o.value===selected))selector.value=selected;
    selector.dataset.owner=owner;
    if(!h.formations?.length){const empty=document.createElement('p');empty.className='v-small';empty.textContent='No custom rosters saved for this guild.';list.append(empty);}
    text(q('#hq-status'),!h.can_manage?'Select the owner of a canonical progression guild to manage it.':!h.backend?'The Guild Headquarters backend update must be running before these actions are available.':h.custom_active?'Custom run active. Canonical progression credit stays protected until a canonical roster is fully assembled.':h.error||'Canonical progression is protected. Custom formations never replace this roster.');
  }
  function renderButtons(){
    const connected=snapshot&&!snapshot.fatal&&Date.now()-receivedAt<30000;
    const state=snapshot?.lifecycle?.state;
    renderServices(connected);
    q('#v-feedback').classList.toggle('is-starting',state==='STARTING');
    const ready=connected&&state==='READY';
    q('#v-play').disabled=!ready||jobRunning||!snapshot?.client?.valid;
    q('#v-play').textContent='PLAY WOW';
    q('#start-server').disabled=!connected||jobRunning||!['STOPPED','FAILED'].includes(state);
    q('#start-server').textContent=state==='STARTING'?'Starting…':'Start Server';
    q('#stop-server').disabled=!connected||(jobRunning&&!['account','guild'].includes(jobAction))||!(snapshot?.services?.auth?.state==='active'||snapshot?.services?.world?.state==='active'||['READY','STARTING','FAILED'].includes(state));
    q('[data-native="create-account"]').disabled=!ready||jobRunning;
    const hint=jobRunning?'Please wait for the current operation to finish.':!connected?'Waiting for server status…':state==='STARTING'?'Server is starting. Play WoW and Create Account unlock when it is fully ready.':!ready?'Start the server to unlock Play WoW and Create Account.':!snapshot?.client?.valid?'Server ready. Choose your WoW client folder in Settings to play.':'Server ready. You can play or create an account.';
    text(q('#server-action-hint'),hint);
    q('[data-native="create-account"]').title=ready?'Create a WoW account':'Start the server and wait until it is ready before creating an account.';
    qa('[data-operation]').forEach(e=>e.disabled=jobRunning);
    qa('[data-native="choose-server"],[data-native="choose-client"]').forEach(e=>e.disabled=jobRunning);
    const hq=snapshot?.headquarters||{};
    qa('[data-hq-action]').forEach(e=>e.disabled=!ready||jobRunning||!hq.can_manage||!hq.backend);
    q('#hq-check').disabled=q('#hq-check').disabled||q('#hq-roster-select').value==='canonical';
    q('#hq-roster-select').disabled=jobRunning;
    q('#account-select').disabled=jobRunning||!snapshot?.game?.accounts?.length;
    q('#character-select').disabled=jobRunning||!snapshot?.game?.characters?.length;
    q('#bot-apply').disabled=jobRunning||snapshot?.population?.target==null;
    target.disabled=jobRunning||snapshot?.population?.target==null;
    q('#bot-less').disabled=target.disabled;q('#bot-more').disabled=target.disabled;
    if(!connected&&snapshot)text(q('#v-state'),'CONNECTION UNAVAILABLE');
  }
  function render(data){
    snapshot=data;receivedAt=Date.now();
    if(!jobRunning)notice('Connected to your local installation');
    if(data.fatal){text(q('#connection-message'),data.fatal);renderButtons();return;}
    const g=data.game||{}, c=g.character, p=g.progression, state=data.lifecycle||{};
    field('name',c?.name||'Character unavailable');
    field('identity',c?'Level '+c.level+' · '+c.race_name+' '+c.class_name+' · '+(c.online?'Online':'Offline'):'Choose a character when game data is available.');
    field('guild',c?.guild?c.guild+' →':'No guild available');
    field('guildname',c?.guild||'Guild unavailable');
    field('members',c?.guild?c.guild_members+' members':'No guild membership');
    field('xp',c?'XP '+Number(c.xp).toLocaleString():'XP unavailable');
    field('raid',p?.currentRaidName||'Progression unavailable');
    field('guildraid',p?.currentRaidName||'Progression unavailable');
    const characterLevel=Number(c?.level)||0;
    field('objective',characterLevel>0?(characterLevel<60?'Eyeing up progress':'Dungeon Ready'):'Objective unavailable');
    text(q('#objective-detail'),characterLevel>0&&characterLevel<60?'Level '+characterLevel+' / 60 · Your journey to dungeon readiness.':characterLevel>=60?(p?.nextObjective||'Waiting for your live progression objective…'):'Select a character to follow their progress.');
    field('guildobjective',p?.nextObjective||'Next guild objective unavailable');
    field('clears',p?p.clearCount+' / '+p.requiredClears:'— / —');
    field('unlock',p?.nextUnlock?'Next: '+p.nextUnlock:'Next unlock unavailable');
    field('gear',p?.guildGearTier||'Gear tier unavailable');
    field('guildsummary',p?'Level '+p.bracket+' progression':'Progression unavailable');
    field('roster',p?p.rosterTotal+' total · '+p.rosterActive+' active · '+p.rosterBench+' bench':'Unavailable');
    const bracketElements=qa('.r-brackets>div');
    [60,70,80].forEach((level,i)=>{
      const active=p&&Number(p.bracket)===level;
      bracketElements[i].dataset.current=String(Boolean(active));
      text(bracketElements[i].querySelector('small'),p?(active?'Current bracket':'Not current'):'Status unavailable');
    });
    // Artwork choice is presentation only; content and unlock text always come from the module.
    const era=p?.bracket===80?'northrend':p?.bracket===70?'outland':'classic';
    const raid=q('.r-raid'), boss=q('.r-boss');
    const isMC=(p?.currentRaidKey||'').toLowerCase().includes('molten')||(p?.currentRaidName||'').toLowerCase()==='molten core';
    raid.classList.toggle('r-era-image',!isMC);raid.style.backgroundImage=isMC?'':'var(--era-'+era+')';
    const ragnaros=(p?.nextObjective||'').toLowerCase().includes('ragnaros');
    const levelling=characterLevel>0&&characterLevel<60;
    boss.classList.toggle('r-eyeing',levelling);boss.classList.toggle('r-era-image',!levelling&&!ragnaros);
    boss.style.backgroundImage=levelling?'url("assets/eye.png")':ragnaros?'':'var(--era-'+era+')';
    boss.setAttribute('aria-label',levelling?'Cyclops eye watching your journey to level 60':'Dungeon readiness and current progression artwork');
    const titles={READY:'SERVER READY ✓',STARTING:'SERVER STARTING',STOPPED:'SERVER STOPPED',FAILED:'SERVER START FAILED',UNAVAILABLE:'SERVER STATUS UNAVAILABLE'};
    text(q('#v-state'),titles[state.state]||titles.UNAVAILABLE);
    text(q('#v-state-detail'),state.detail||'Waiting for launcher status');
    q('#v-steps').hidden=state.state!=='STARTING';
    text(q('#v-steps'),['Database '+(state.mysql?'✓':'pending'),'Authentication '+(state.auth?'✓':'pending'),'World '+(state.world?'running · awaiting READY':'starting…')].join('\n'));
    text(q('#connection-message'),[g.error,g.progression_error].filter(Boolean).join(' '));
    text(q('#v-updated'),'Refreshed '+new Date(data.time*1000).toLocaleTimeString()+(p?' · progression snapshot '+p.age+'s old'+(p.age>60?' — may be stale':''):''));
    const accountSelector=q('#account-select');
    if(document.activeElement!==accountSelector){
      accountSelector.replaceChildren(new Option('Choose account…',''));
      for(const account of g.accounts||[])accountSelector.add(new Option(account.name,String(account.id)));
      accountSelector.value=g.account?String(g.account.id):'';
    }
    const selector=q('#character-select');
    if(document.activeElement!==selector||selector.dataset.account!==String(g.account?.id||'')){
      selector.dataset.account=String(g.account?.id||'');
      selector.replaceChildren();
      if(!g.characters?.length){const o=new Option('No character data','');selector.add(o);}
      else for(const char of g.characters){const o=new Option(char.name+' · '+char.level,String(char.guid));selector.add(o);}
      if(c)selector.value=String(c.guid);
    }
    text(q('#client-path'),data.config.client_dir||'Not selected');
    text(q('#server-path'),data.config.server_root);
    text(q('#bot-current'),data.population.current==null?'Unavailable':data.population.current);
    text(q('#bot-age'),data.population.report_age==null?'No population report': 'Report '+data.population.report_age+'s old'+(data.population.report_age>60?' · may be stale':''));
    if(!populationEdited)target.value=data.population.target??'';
    const moduleRows=qa('[data-pane="modules"]>.v-row');
    const names=['AzerothCore','mod-playerbots','mod-wow-progression'];
    moduleRows.forEach((row,i)=>text(row.querySelector('.v-small'),i===0?(data.modules.core_binary?'CORE · binary present':'CORE · binary not found'):(data.modules.source_modules.includes(names[i])?'CORE · source present':'CORE · source not found')));
    const optional=q('#optional-modules');optional.replaceChildren();
    for(const name of data.modules.source_modules.filter(n=>!names.includes(n))){const el=document.createElement('div');el.className='v-row';el.textContent=name+' · source present';optional.append(el);}
    if(!optional.children.length)text(optional,'No optional module sources detected.');
    renderHeadquarters();
    renderClient(data.client);renderImages();renderButtons();
  }
  window.Cyclops={receive(kind,value){
    if(kind==='snapshot')render(value);
    else if(kind==='images'){images=value;renderImages();}
    else if(kind==='client')renderClient(value);
    else if(kind==='notice')notice(value);
    else if(kind==='progress')notice(value);
    else if(kind==='job'){
      jobRunning=value.running;jobAction=value.action||jobAction;renderButtons();
      text(q('#operation-log'),value.log);
      q('#operation-details').open=false;
      notice(value.running?'Working…':value.exit_code===0?'Operation completed.':value.log||'Operation failed or was interrupted.');
    }
  }};
  setInterval(renderButtons,5000);
})();
