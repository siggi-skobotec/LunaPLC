import {tr, locale, translate, message} from "/i18n.js";
import {isExpert, onExpertChange} from "/expert-mode.js";
// SPDX-License-Identifier: Apache-2.0
const temperature=(r,zero)=>{const d=zero-274;return r.a+r.b*d-0.1652/900*d*d;};
export function mount(root){
  translate(root);
  const $=id=>root.getElementById(id), fmt=(x,n=2)=>Number.isFinite(x)?x.toLocaleString(locale,{minimumFractionDigits:n,maximumFractionDigits:n}):'—';
  const reading=(id,x,unit,n=2)=>{$(id).textContent=Number.isFinite(x)?`${fmt(x,n)} ${unit}`:'—';};
  let stopped=false,state=null,busy=false,logCursor=0,lines=[],deviceGeneration=null,bridgeId=null;
  async function json(url,body){if(body&&!isExpert())throw Error(tr('expert_required'));const r=await fetch(url,{cache:'no-store',...(body?{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)}:{})});const data=await r.json();if(!r.ok)throw Error(data.error??tr("monitor_unavailable"));return data;}
  function buttons(){
    $('cal-toggle').disabled=!isExpert()||busy||!state?.cal_fresh||!state?.cal||!!state.cal_pending;
    $('write-zero').disabled=!isExpert()||busy||!state?.can_write_zero;
    $('offset-save').disabled=!isExpert()||busy||!state?.can_write_offset;
    $('offset-input').disabled=!isExpert()||busy||!state?.can_write_offset;
  }
  const stopExpert=onExpertChange(active=>{for(const panel of root.querySelectorAll('[data-expert-only]'))panel.hidden=!active;buttons();});
  function draw(){
    const canvas=$('chart'),ctx=canvas.getContext('2d'),w=Math.max(320,canvas.getBoundingClientRect().width),h=Math.max(120,canvas.getBoundingClientRect().height),dpr=window.devicePixelRatio||1;
    canvas.width=Math.round(w*dpr);canvas.height=h*dpr;ctx.scale(dpr,dpr);ctx.clearRect(0,0,w,h);
    const rows=state?.records??[],zero=state?.settings?.zero_mv;if(!rows.length)return;
    const end=rows.at(-1).end, curves=[];
    if(zero!=null&&$('curve-current').checked)curves.push({value:r=>temperature(r,zero)+(state.offset_k??0),color:'#55aaff',dash:[],width:2});
    if(state.previous_zero!=null&&$('curve-previous').checked)curves.unshift({value:r=>temperature(r,state.previous_zero)+(state.previous_offset??0),color:'#999999',dash:[],width:2});
    if($('curve-board').checked)curves.push({value:r=>r.board,color:'#ff6868',dash:[1,4],width:1});
    if(!curves.length){ctx.fillStyle='#acbac8';ctx.font='14px system-ui';ctx.fillText(tr("no_curve_selected"),76,40);return;}
    const values=curves.flatMap(c=>rows.map(c.value)).filter(Number.isFinite);if(!values.length)return;
    const lo=Math.min(...values),hi=Math.max(...values),pad=Math.max(.1,(hi-lo)*.12),min=lo-pad,max=hi+pad;
    ctx.font='12px system-ui';ctx.lineWidth=1;ctx.setLineDash([]);
    // Formatting is only for labels. Plot coordinates always use unrounded data.
    const ticks=Array.from({length:5},(_,i)=>min+(max-min)*i/4);
    const left=Math.max(76,...ticks.map(v=>ctx.measureText(fmt(v,2)).width+16)),right=w-16,top=24,bottom=h-38,x=t=>left+(t-(end-1800))/1800*(right-left),y=v=>bottom-(v-min)/(max-min)*(bottom-top);
    for(const v of ticks){ctx.strokeStyle='#334252';ctx.beginPath();ctx.moveTo(left,y(v));ctx.lineTo(right,y(v));ctx.stroke();ctx.fillStyle='#b7c4d0';ctx.fillText(fmt(v,2),3,y(v)+4);}
    ctx.fillText('°C',5,14);
    for(let i=0;i<=6;i++){const t=end-1800+i*300;ctx.fillText(i===6?tr("now"):`${-30+i*5} min`,x(t)-16,h-12);}
    for(const c of curves){
      ctx.strokeStyle=c.color;ctx.lineWidth=c.width;ctx.lineCap=c.width===1?'round':'butt';ctx.setLineDash(c.dash);
      ctx.beginPath();let prev=null,opacity=1;
      for(const r of rows){
        const value=c.value(r);if(!Number.isFinite(value)){prev=null;continue;}
        const px=x(r.end-(r.count-1)/2),py=y(value);
        const connected=prev&&prev.record.end===r.end-r.count;
        // Keep calibration colors; 45% transparency means 55% opacity.
        const nextOpacity=r.count===10||(connected&&prev.record.count===10)?0.55:1;
        if(!connected||nextOpacity!==opacity){
          ctx.stroke();ctx.beginPath();opacity=nextOpacity;ctx.globalAlpha=opacity;
          ctx.moveTo(connected?prev.x:px,connected?prev.y:py);
        }
        if(connected)ctx.lineTo(px,py);
        prev={record:r,x:px,y:py};
      }
      ctx.stroke();ctx.globalAlpha=1;
    }
    ctx.setLineDash([]);ctx.lineCap='butt';
  }
  async function update(){
    try{
      const response=await json('/api/v1/thermocouple');if(stopped)return;
      if(deviceGeneration!==response.generation||bridgeId!==response.bridge_id){offsetEdited=false;offsetError=null;}
      deviceGeneration=response.generation;bridgeId=response.bridge_id;state=response.data;
      $('cal-toggle').textContent=state.cal?.enabled?tr("disable_cal_open"):tr("enable_cal_short");
      $('cal-state').textContent=!state.cal_fresh?tr("cal_status_unavailable"):tr("device_confirmed_cal_0_1",{0:(state.cal?.enabled?tr("on"):tr("off")),1:(state.cal?.result>=2?tr("switching_failed_rejected"):'')});
      const lab=state.lab;
      $('progress').textContent=state.lab_fresh&&lab?(lab.result===0?tr("ten_new_measurements_will_be_collected_after_starting"):tr("0_1_samples_mean_2_mv",{0:(lab.count),1:(lab.target),2:(fmt(lab.mean_mv))})):tr("laboratory_calibration_requires_firmware_revision_11_or_newer");
      $('cal-message').textContent=message(state.save_error)||(state.cal_pending?tr("waiting_for_cal_confirmation"):
        !state.lab_fresh?tr("no_fresh_calibration_status"):
        lab?.result===1?tr("collecting_new_one_second_measurements"):
        lab?.result===2?tr("zero_saved_and_read_back_from_eeprom"):
        lab?.result===3?tr("calibration_aborted_rejected_previous_zero_remains_active"):
        lab?.result===4?tr("eeprom_write_readback_failed_previous_zero_remains_active"):
        state.pending?tr("start_sent_awaiting_device_confirmation"):
        state.can_write_zero?tr("ready_for_laboratory_zero_calibration"):tr("enable_cal_and_wait_for_settling"));
      const f=state.fit,last=state.live_record,zero=state.settings?.zero_mv;
      // Normal voltage/temperature rows share the same live sample. During CAL,
      // only electrical diagnostics remain valid; no stale board temperature.
      const normal=state.fresh&&last&&!state.cal?.enabled;
      const adc=normal?last.signal:state.cal_fresh?state.cal?.voltage_mv:null;
      const u=Number.isFinite(adc)&&Number.isFinite(zero)?(adc-zero)/30:null;
      const delta=Number.isFinite(u)?u*(19.542-0.1652*u):null;
      reading('raw-voltage',adc,'mV');reading('zero-voltage',zero,'mV');
      reading('thermo-voltage',Number.isFinite(u)?u*1000:null,'µV',0);reading('delta-temp',delta,'K');
      reading('board-temp',normal?last.board:null,'°C');
      reading('live',normal&&Number.isFinite(zero)?temperature(last,zero)+(state.offset_k??0):null,'°C');
      reading('temperature-offset',state.offset_k??0,'K');
      $('offset-status').textContent=offsetError??tr(state.offset_message??(state.offset_fresh?'offset_ready':state.offset?'offset_stale':'offset_unsupported'));
      if(!offsetEdited&&!state.offset_pending)$('offset-input').value=state.offset_k??0;
      reading('drift',normal?f.drift_c:null,'K');reading('noise',normal?f.noise_c:null,'K',4);
      $('curve-previous').disabled=state.previous_zero==null;
      $('drift-label').textContent=tr("drift_0_s",{0:(f.window_seconds)});
      $('state').textContent=state.cal?.enabled?tr("cal_active_temperature_measurement_paused"):state.fresh?'':tr("no_fresh_temperature_data_settling");
      $('measurement-note').textContent=state.cal?.enabled?tr("cal_active_u_thermo_and_t_show_only_the_electrical_zero_residual_not"):'';
      $('window').textContent=tr("evaluated_0_1_live_seconds_2",{0:(f.seconds),1:(f.window_seconds),2:(f.complete?'':tr("window_incomplete_measurement_gap"))});
      $('calibration').textContent=zero==null?tr("loading_zero"):tr("calibration_revision_0_u_cal_is_the_last_confirmed_stored_value",{0:(state.settings.revision)});
      buttons();draw();
      const log=await json(`/api/v1/logs?after=${logCursor}&limit=100`);if(stopped)return;
      const records=log.data?.records??[];logCursor=log.data?.next??logCursor;
      lines.push(...records.map(r=>r.text??r.message??JSON.stringify(r)));lines=lines.slice(-200);$('logs').textContent=lines.join('\n');
    }catch(e){if(stopped)return;if(state){state.can_write_zero=false;state.can_write_offset=false;state.cal_fresh=false;}for(const id of ['raw-voltage','thermo-voltage','delta-temp','board-temp','live','drift','noise'])$(id).textContent='—';$('state').textContent=message(e.message);buttons();}
    finally{if(!stopped)setTimeout(update,1000);}
  }
  async function command(action,body){
    busy=true;buttons();
    try{await json('/api/v1/thermocouple/'+action,body);$('cal-message').textContent=tr("sent_awaiting_device_confirmation");}
    catch(e){$('cal-message').textContent=message(e.message);}
    finally{busy=false;buttons();}
  }
  const toggleCal=()=>command('cal',{enabled:!state.cal.enabled});
  const writeZero=()=>command('zero',{});
  let offsetEdited=false,offsetError=null;
  const editOffset=()=>{offsetEdited=true;offsetError=null;};
  const saveOffset=async event=>{
    event.preventDefault();
    if(!$('offset-form').reportValidity()||!state?.can_write_offset)return;
    offsetError=null;busy=true;buttons();
    try{await json('/api/v1/thermocouple/offset',{offset_k:Number($('offset-input').value),generation:deviceGeneration,bridge_id:bridgeId});offsetEdited=false;$('offset-status').textContent=tr('offset_pending');}
    catch(e){offsetError=tr('offset_unconfirmed')+' '+message(e.message);$('offset-status').textContent=offsetError;}
    finally{busy=false;buttons();}
  };
  $('offset-form').addEventListener('submit',saveOffset);$('offset-input').addEventListener('input',editOffset);
  $('cal-toggle').addEventListener('click',toggleCal);$('write-zero').addEventListener('click',writeZero);
  $('curve-current').addEventListener('change',draw);$('curve-previous').addEventListener('change',draw);
  $('curve-board').addEventListener('change',draw);
  const compact=()=>{$('overview').classList.toggle('compact',$('compact-view').checked);draw();};
  $('compact-view').addEventListener('change',compact);
  const resize=new ResizeObserver(draw);resize.observe($('chart'));update();
  return()=>{stopped=true;stopExpert();$('offset-form').removeEventListener('submit',saveOffset);$('offset-input').removeEventListener('input',editOffset);$('compact-view').removeEventListener('change',compact);resize.disconnect();$('cal-toggle').removeEventListener('click',toggleCal);$('write-zero').removeEventListener('click',writeZero);$('curve-current').removeEventListener('change',draw);$('curve-previous').removeEventListener('change',draw);$('curve-board').removeEventListener('change',draw);};
}
