(function(){
var C=window.ROOKIE||window.GLITCH||{},$=function(s,r){return (r||document).querySelector(s)};
var mem={get:function(){try{return sessionStorage.getItem('rc-email')||''}catch(e){return ''}},set:function(v){try{sessionStorage.setItem('rc-email',v)}catch(e){}}};
if(C.goatcounter){var g=document.createElement('script');g.async=true;g.src='https://gc.zgo.at/count.js';g.setAttribute('data-goatcounter','https://'+C.goatcounter+'.goatcounter.com/count');document.head.appendChild(g)}
function track(n){try{if(window.goatcounter&&goatcounter.count)goatcounter.count({path:n,title:n,event:true})}catch(e){}}
function link(v){v=String(v||'').trim();return /^\d+$/.test(v)?'https://app.kit.com/forms/'+v+'/subscriptions':v}
function send(url,email){
  var d=new FormData();d.append('email_address',email);
  return fetch(url,{method:'POST',body:d,headers:{Accept:'application/json'}}).then(function(r){return r.json().catch(function(){return {status:r.ok?'success':'failed'}})},function(){
    // The browser may hide the reply. Send again without reading it. This rejects only if the request can't leave.
    return fetch(url,{method:'POST',body:d,mode:'no-cors'}).then(function(){return {status:'success'}})
  }).then(function(j){
    if(j&&j.status==='success')return null;
    // Kit sometimes asks a person to pass a quick check on its own page before it saves the address.
    if(j&&j.status==='quarantined'&&/^https:\/\/([a-z0-9-]+\.)*(kit|convertkit)\.com\//.test(j.url||''))return j.url;
    var e=new Error('refused');e.refused=true;throw e})}
var good=function(v){return /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/.test(v)};
function say(el,t,bad){el.textContent=t;el.className='formmsg'+(bad?' bad':'')}
function wire(form,url,done,name){
  var input=$('input[type=email]',form),msg=$('.formmsg',form),btn=$('button',form),label=btn.textContent;
  form.noValidate=true;
  form.addEventListener('submit',function(e){e.preventDefault();var v=input.value.trim();
    if($('[name=website]',form).value)return;
    if(!good(v)){input.setAttribute('aria-invalid','true');say(msg,'Check the email address. It should look like name@example.com.',1);input.focus();return}
    input.removeAttribute('aria-invalid');
    if(!url){say(msg,'This form isn\u2019t connected to an email list yet, so nothing was saved.',1);
      if(form.dataset.next){var a=document.createElement('a');a.href=form.dataset.next;a.textContent='See the thank-you page';msg.append(' ',a)}return}
    btn.disabled=true;btn.textContent='Sending\u2026';say(msg,'');
    send(url,v).then(function(check){mem.set(v);if(!check){track(name);return done(v)}
      btn.textContent=label;say(msg,'One more step: ');var a=document.createElement('a');a.href=check;a.target='_blank';a.rel='noopener';a.textContent='finish signing up in a new tab';msg.append(a,'. It\u2019s a quick check that you\u2019re a person.');a.focus();
      a.addEventListener('click',function(){track(name+'-check');setTimeout(function(){done(v,1)},400)})}).catch(function(x){btn.disabled=false;btn.textContent=label;say(msg,x&&x.refused?'That address wasn\u2019t accepted. Check it, or try another one.':'That didn\u2019t go through. Check your connection and try again.',1)})})}
document.querySelectorAll('form[data-form=guide]').forEach(function(f){wire(f,link(C.guideForm),function(){location.href=f.dataset.next},'signup')});
document.querySelectorAll('form[data-form=whats-inside]').forEach(function(f){wire(f,link(C.whatsInsideForm),function(){location.href=f.dataset.next},'signup-whats-inside')});
document.querySelectorAll('form[data-form=whats-inside]').forEach(function(f){wire(f,link(C.whatsInsideForm),function(){location.href=f.dataset.next},'signup-whats-inside')});
var r=$('form[data-form=founding]');
if(r){var known=mem.get(),i=$('input[type=email]',r);if(known){i.value=known}
  $('button',r).addEventListener('click',function(){track('reserve-click')});
  wire(r,link(C.foundingForm),function(v,check){var ok=document.createElement('p');ok.className='saved';ok.tabIndex=-1;ok.textContent=check?'Finish the check in the other tab, and you\u2019re on the founding list.':'You\u2019re on the founding list. We\u2019ll email '+v+' when spots open.';r.replaceWith(ok);ok.focus()},'reserve-saved')}
var p=$('#power');
if(p)p.addEventListener('click',function(){var on=p.getAttribute('aria-pressed')!=='true';p.setAttribute('aria-pressed',on);p.textContent=on?'Turn power off':'Turn power on';$('#demo').classList.toggle('on',on);$('#demosay').textContent=on?'It works! Current flows all the way around the loop.':'This is Circuit 1 from the guide. Go ahead, switch it on.'});
var c=$('#contact');if(c&&C.contactEmail){c.textContent=' You can also write to '+C.contactEmail+'.'}
})();
