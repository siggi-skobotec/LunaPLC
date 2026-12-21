// SPDX-License-Identifier: Apache-2.0
import {tr} from '/i18n.js';
import {isExpert, onExpertChange} from '/expert-mode.js';
export function mountUpdate(){
 const $=id=>document.getElementById(id);let token=null,inflight=false,acceptPreview=true,selectionRevision=0;
 const activeStates=['inspect','starting','shutdown','upload','verify','restart'];
 async function send(action,body,headers={}){
  const response=await fetch('/api/v1/update/'+action,{method:'POST',headers,body});
  const data=await response.json();if(!response.ok)throw Error(data.error||'update_failed');return data;
 }
 const invalidate=()=>{selectionRevision++;token=null;acceptPreview=false;$('update-start').hidden=true;};
 $('update-file').onchange=invalidate;
 onExpertChange(active=>{invalidate();$('update-expert-note').hidden=!active;});
 $('update-preview').onclick=async()=>{try{
  const file=$('update-file').files[0];if(!file||file.size<32||file.size>16785408)throw Error('invalid_image_size');
  inflight=true;token=null;$('update-start').hidden=true;
  const expert=isExpert(),revision=selectionRevision;
  await send('preview',file,{'Content-Type':'application/octet-stream','X-Luna-Expert':expert?'1':'0'});
  acceptPreview=selectionRevision===revision;
 }catch(e){$('update-state').textContent=tr(e.message);}finally{inflight=false;}};
 $('update-start').onclick=async()=>{try{
  if(!token||!confirm(tr('update_confirm_shutdown')))return;
  const selected=token;token=null;$('update-start').hidden=true;
  await send('start',JSON.stringify({token:selected}),{'Content-Type':'application/json'});
 }catch(e){$('update-state').textContent=tr(e.message);}};
 async function refresh(){try{
  const response=await fetch('/api/v1/update',{cache:'no-store'});if(!response.ok)throw Error('update_failed');
  const data=await response.json();$('update-port').textContent=data.port||tr('update_disabled');
  $('update-setup').hidden=data.state!=='disabled';
  $('update-state').textContent=data.error?tr(data.error):tr(data.state==='preview'?'update_preview_state':'update_'+data.state);
  $('update-progress').value=data.progress||0;
  const idle=['idle','preview','error','success'].includes(data.state);
  $('update-preview').disabled=!idle||inflight||!$('update-file').files.length;
  // Choosing a local file needs no device or configured update port.
  $('update-file').disabled=activeStates.includes(data.state)||inflight;
  if(data.state==='preview'&&data.preview&&acceptPreview){
   const p=data.preview;token=data.token;$('update-start').hidden=!p.allowed;
   $('update-detail').textContent=p.allowed?'SHA256: '+p.image.sha256:tr(p.reason);
   $('update-comparison').replaceChildren();
   for(const [label,a,b] of [
    ['project',p.current.target.project_name,p.image.metadata.project_name],
    ['firmware_version',p.current.version,p.image.version.slice(0,3).join('.')+'+'+p.image.version[3]],
    ['hardware_serial_number',p.current.serial,p.current.serial],
    ['mcu',p.current.target.mcu,p.image.metadata.mcu],
    ['update_layout',p.current.target.layout,p.image.metadata.layout]]){
     const row=document.createElement('tr');for(const v of [tr(label),a,b]){const cell=document.createElement('td');cell.textContent=v;cell.style.padding='8px 16px';row.append(cell);}$('update-comparison').append(row);
   }
   for(const [i,component] of (p.components||[]).entries()){
    const row=document.createElement('tr');
    for(const value of [component.metadata.core,p.current.components[i].sha256,component.sha256]){
     const cell=document.createElement('td');cell.textContent=value;cell.style.padding='8px 16px';cell.style.overflowWrap='anywhere';row.append(cell);
    }
    $('update-comparison').append(row);
   }
  }else{token=null;$('update-start').hidden=true;}
 }catch(e){token=null;$('update-start').hidden=true;$('update-preview').disabled=true;$('update-state').textContent=tr(e.message);}setTimeout(refresh,1000);}
 refresh();
}
