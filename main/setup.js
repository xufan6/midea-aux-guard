// Keep feedback next to the action, including with a mobile keyboard open.
function feedback(target,action,text,progress=false,field=null){
  for(const input of document.querySelectorAll('[aria-invalid]'))input.removeAttribute('aria-invalid');
  if(field&&text&&!progress)field.setAttribute('aria-invalid','true');
  if(action)action.before(target);
  target.classList.toggle('progress',progress);
  target.textContent=text;
  if(!text||!action)return;
  const reveal=()=>{
    if(!target.textContent||target.hidden)return;
    const rect=target.getBoundingClientRect();
    const top=window.visualViewport?.offsetTop||0;
    const bottom=top+(window.visualViewport?.height||innerHeight);
    if(rect.top<top+8||rect.bottom>bottom-8)target.scrollIntoView({block:'center'});
  };
  requestAnimationFrame(reveal);
  setTimeout(reveal,250);
}
function resetScroll(){
  document.activeElement?.blur();
  window.scrollTo(0,0);
}
