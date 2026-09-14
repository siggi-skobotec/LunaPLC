import {tr, locale, translate, message} from "/i18n.js";
/* SPDX-License-Identifier: Apache-2.0 */
export function mount(root){
 translate(root);

const $=id=>root.getElementById(id), esc=v=>String(v??'–').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
let online=false,pendingCommand=null;
let pendingSettings=null,settingsInitialized=false,settingsAvailable=false,lastGeneration=null;
async function saveSettings(event){
 event.preventDefault();
 const value=Number($('dewpoint-temperature').value);
 if(!settingsAvailable||pendingSettings||!Number.isInteger(value)||value<30||value>500)return;
 pendingSettings={sending:true};$('dewpoint-save').disabled=true;
 $('dewpoint-result').textContent=tr("sending_value");
 try{
  const response=await fetch('/api/v1/processes/128/objects/settings/commands/dewpoint',{
   method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({temperature_c:value})});
  const result=await response.json();if(!response.ok)throw Error(result.error||tr("http_0",{0:(response.status)}));
  pendingSettings={...result,value,deadline:Date.now()+15000};
  $('dewpoint-result').textContent=tr("sent_awaiting_eeprom_readback_confirmation");
 }catch(e){pendingSettings=null;$('dewpoint-result').textContent=tr("result_unconfirmed_0_do_not_resend_automatically",{0:(message(e.message))});}
}
function renderSettings(snapshot){
 const s=snapshot.data.settings,meta=snapshot.records.settings;
 if(lastGeneration!==snapshot.generation){
  if(lastGeneration!==null&&pendingSettings){pendingSettings=null;$('dewpoint-result').textContent=tr("mcu_restarted_save_not_confirmed");}
  settingsInitialized=false;lastGeneration=snapshot.generation;
 }
 settingsAvailable=online&&!!s&&!meta?.stale&&snapshot.data.manifest.some(p=>p.id===128&&(p.capabilities&0x40));
 $('dewpoint-temperature').disabled=!settingsAvailable;
 if(s){
  if(!settingsInitialized){$('dewpoint-temperature').value=s.temperature_c;settingsInitialized=true;}
  $('dewpoint-current').textContent=tr("active_0_c_1_2_write_attempts_3_errors_4_5_max_6_s",{0:(s.temperature_c),1:(s.persisted?tr("eeprom_confirmed"):tr("persistence_unconfirmed_fallback_value")),2:(meta?.stale?tr("stale"):''),3:(s.write_attempts),4:(s.failures),5:(s.last_error),6:(s.maximum_us)});
 }else{$('dewpoint-current').textContent=tr("no_eeprom_diagnostics_yet_new_e31b_firmware_required");}
 const p=pendingSettings;
 if(p&&!p.sending){
  if(settingsAvailable&&s.has_result&&s.host_session_id===p.bridge_id&&s.command_sequence===p.sequence&&snapshot.generation===p.generation){
   $('dewpoint-result').textContent=s.persisted&&s.last_error===0&&s.temperature_c===p.value?
    tr("persistently_stored_0_c",{0:(s.temperature_c)}):tr("saving_failed_0_1_c_remains_active",{0:(s.last_error),1:(s.temperature_c)});
   pendingSettings=null;
  }else if(Date.now()>p.deadline){pendingSettings=null;$('dewpoint-result').textContent=tr("no_matching_confirmation_received_outcome_unknown_check_current_valu");}
 }
 $('dewpoint-save').disabled=!settingsAvailable||!!pendingSettings;
}
async function get(path){const r=await fetch(path,{cache:'no-store'});if(!r.ok)throw Error(tr("http_0",{0:(r.status)}));return r.json()}
async function command(port,name,enabled){$('command-status').textContent=tr("port_0_sending_command",{0:(port)});try{const r=await fetch(`/api/v1/processes/128/objects/${port}/commands/${name}`,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({enabled})});const body=await r.json();if(!r.ok)throw Error(body.error||tr("http_0",{0:(r.status)}));pendingCommand={port,name,enabled,sequence:body.sequence};$('command-status').textContent=tr("port_0_sent_sequence_1_awaiting_confirmation_in_the_next_status",{0:(port),1:(body.sequence)})}catch(e){pendingCommand=null;$('command-status').textContent=tr("error_0",{0:(message(e.message))})}}
// Delegated handlers work inside the project Shadow DOM without global functions.
function button(port,name,value,current,on,off){return `<button type="button" ${online?'':'disabled'} class="${current===value?'active':''}" data-port="${port}" data-command="${name}" data-enabled="${value}">${value?on:off}</button>`}
const reportName=['W','V','F','–'],reportClass=['waiting','valid','fault','unknown'];
function report(label,value){return value==null?`${label}:–`:`<span class="report ${reportClass[value]}">${label}:${reportName[value]}</span>`}
function yes(value){return `<span class="${value?'valid':'unknown'}">${value?tr("yes"):tr("no")}</span>`}
function renderSensors(data){let rows='';for(let port=2;port<=9;port++){const s=data.sensors[String(port)];if(!s){rows+=tr("tr_td_0_td_td_colspan_6_waiting_for_status_td_tr",{0:(port)});continue}if(pendingCommand&&pendingCommand.port===port){const observed=pendingCommand.name==='power'?s.powered:s.dewpoint_override;if(observed===pendingCommand.enabled){$('command-status').textContent=tr("port_0_sequence_1_confirmed_by_current_status",{0:(port),1:(pendingCommand.sequence)});pendingCommand=null}}const temp=s.temperature_valid?tr("b_0_c_b_br_span_class_1_age_2_ms_span",{0:(esc(s.temperature_c)),1:((s.thermocouple_age_ms??99999)>3000?'fault':'unknown'),2:(esc(s.thermocouple_age_ms))}):'–';const gas=s.values_valid?`${esc(s.nox_ppm)} ppm<br>${esc(s.oxygen_percent)} % O₂`:'–';const r=s.report_states;const reports=r?`${report('P',r.power)} ${report('H',r.heater_temperature)} ${report('N',r.nox)} ${report('O',r.oxygen)}`:tr("firmware_update_required");const gates=tr("div_class_gates_requested_0_br_condition_met_1_br_drwready_sent_2_di",{0:(yes(s.dewpoint_requested)),1:(yes(s.dewpoint_condition_met)),2:(yes(s.dewpoint_released))});rows+=`<tr><td><b>${port}</b></td><td>${button(port,'power',true,s.powered,tr("on_2"),tr("on_2"))} ${button(port,'power',false,s.powered,tr("off_2"),tr("off_2"))}</td><td>${temp}</td><td>${s.can_communication?tr("active"):'–'}${s.can_age_ms==null?'':' · '+esc(s.can_age_ms)+' ms'}</td><td>${gas}</td><td>${reports}</td><td>${button(port,'dewpoint-override',true,s.dewpoint_override,tr("override"),tr("on_2"))} ${button(port,'dewpoint-override',false,s.dewpoint_override,tr("override_off"),tr("off_2"))}<br>${gates}</td></tr>`} $('sensors').innerHTML=rows;let can='';for(let bus=0;bus<4;bus++){const c=data.can_buses[String(bus)];can+=c?`<tr><td>${bus}</td><td>${esc(c.state)}</td><td>${esc(c.received_frames)}</td><td>${esc(c.receive_drops)}</td><td>${esc(c.transmitted_drw_frames)}</td><td>${esc(c.transmit_errors)}</td></tr>`:tr("tr_td_0_td_td_colspan_5_waiting_td_tr",{0:(bus)})}$('can').innerHTML=can}
function refreshCanRecovery(snapshot){try{
 const states=[tr("running"),tr("stopping"),tr("waiting"),tr("starting"),tr("recovery_failed")];
 const lines=Object.entries(snapshot.data.can_buses).map(([bus,c])=>{
   if(c.recovery_state===undefined)return tr("bus_0_older_firmware_without_recovery_diagnostics",{0:(bus)});
   const meta=snapshot.records[`can_buses/${bus}`];
   return tr("bus_0_1_tx_2_max_pending_3_ms_recovery_4_errors_5_ack_errors_6_last_",{0:(bus),1:(states[c.recovery_state]??c.recovery_state),2:(c.tx_pending?tr("pending_for")+c.pending_age_ms+' ms':tr("idle")),3:(c.maximum_pending_ms),4:(c.recovery_count),5:(c.recovery_errors),6:(c.ack_errors),7:(c.last_tx_error),8:(c.last_recovery_error),9:(c.recovery_max_us),10:(meta?.age_ms??'?'),11:(meta?.stale?tr("stale"):'')});
 });
 const missing=Object.entries(snapshot.data.sensors).filter(([port,s])=>s.nox_missing&&!snapshot.records[`sensors/${port}`]?.stale).map(([port])=>port);
 if(missing.length)lines.push(tr("temperature_available_nox_expected_but_not_received_ports_0",{0:(missing.join(', '))}));
 $('can-recovery').textContent=lines.join('\n');$('can-recovery').style.whiteSpace='pre-wrap';
}catch(e){$('can-recovery').textContent=tr("diagnostics_unavailable_0",{0:(message(e.message))})}}

let stopped=false,timer;
function click(event){const button=event.target.closest('button[data-command]');if(button&&!button.disabled)command(Number(button.dataset.port),button.dataset.command,button.dataset.enabled==='true');}
root.addEventListener('click',click);
$('dewpoint-form').addEventListener('submit',saveSettings);
async function refresh(){try{const snapshot=await get('/api/v1/diagnostics');if(stopped)return;online=snapshot.connection.state==='online';renderSensors(snapshot.data);refreshCanRecovery(snapshot);renderSettings(snapshot);}catch(e){online=false;settingsAvailable=false;for(const b of root.querySelectorAll('button'))b.disabled=true;$('command-status').textContent=message(e.message);}if(!stopped)timer=setTimeout(refresh,1000);}
refresh();
return ()=>{stopped=true;clearTimeout(timer);root.removeEventListener('click',click);$('dewpoint-form').removeEventListener('submit',saveSettings);};


}
