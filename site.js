(function(){
var C=window.ROOKIE||window.GLITCH||{},$=function(s,r){return (r||document).querySelector(s)};
var mem={get:function(){try{return sessionStorage.getItem('rc-email')||''}catch(e){return ''}},set:function(v){try{sessionStorage.setItem('rc-email',v)}catch(e){}}};
if(C.goatcounter){var g=document.createElement('script');g.async=true;g.src='https://gc.zgo.at/count.js';g.setAttribute('data-goatcounter','https://'+C.goatcounter+'.goatcounter.com/count');document.head.appendChild(g)}
function track(n){try{if(window.goatcounter&&goatcounter.count)goatcounter.count({path:n,title:n,event:true})}catch(e){}}
function send(url,email){
  var d=new FormData();d.append('fields[email]',email);d.append('ml-submit','1');d.append('anticsrf','true');
  return fetch(url,{method:'POST',body:d}).then(function(r){return r.json().catch(function(){return {success:r.ok}})},function(){
    // The browser may hide the reply. Send again without reading it. This rejects only if the request can't leave.
    return fetch(url,{method:'POST',body:d,mode:'no-cors'}).then(function(){return {success:true}})
  }).then(function(j){if(j&&j.success===false){var e=new Error('refused');e.refused=true;throw e}})}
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
    send(url,v).then(function(){mem.set(v);track(name);done(v)}).catch(function(x){btn.disabled=false;btn.textContent=label;say(msg,x&&x.refused?'That address wasn\u2019t accepted. Check it, or try another one.':'That didn\u2019t go through. Check your connection and try again.',1)})})}
document.querySelectorAll('form[data-form=guide]').forEach(function(f){wire(f,C.guideForm,function(){location.href=f.dataset.next},'signup')});
var r=$('form[data-form=founding]');
if(r){var known=mem.get(),i=$('input[type=email]',r);if(known){i.value=known}
  $('button',r).addEventListener('click',function(){track('reserve-click')});
  wire(r,C.foundingForm,function(v){var ok=document.createElement('p');ok.className='saved';ok.tabIndex=-1;ok.textContent='You\u2019re on the founding list. We\u2019ll email '+v+' when spots open.';r.replaceWith(ok);ok.focus()},'reserve-saved')}
var p=$('#power');
if(p)p.addEventListener('click',function(){var on=p.getAttribute('aria-pressed')!=='true';p.setAttribute('aria-pressed',on);p.textContent=on?'Turn power off':'Turn power on';$('#demo').classList.toggle('on',on);$('#demosay').textContent=on?'It works! Current flows all the way around the loop.':'This is Circuit 1 from the guide. Go ahead, switch it on.'});
var c=$('#contact');if(c&&C.contactEmail){c.textContent=' You can also write to '+C.contactEmail+'.'}
})();
