const LANG_STORAGE_KEY='midea_aux_guard_lang';
class I18nError extends Error{
  constructor(key,...args){
    super(key);
    this.i18nKey=key;
    this.i18nArgs=args;
  }
}
function detectLang(){
  const list=[...(navigator.languages||[]),navigator.language];
  for(const tag of list){
    const base=String(tag||'').trim().toLowerCase().split(/[-_]/)[0];
    if(base==='zh')return 'zh';
    if(base==='en')return 'en';
  }
  return 'en';
}
function readSavedLang(){
  try{
    const saved=sessionStorage.getItem(LANG_STORAGE_KEY);
    return saved==='zh'||saved==='en'?saved:'';
  }catch{return '';}
}
function saveLang(next){
  try{sessionStorage.setItem(LANG_STORAGE_KEY,next);}catch{}
}
// Translate only explicit UI labels. Network names and device names are user data.
function createI18n(dict={},onChange){
  let lang=readSavedLang()||detectLang();
  const labels=Array.from(document.querySelectorAll('[data-zh]'),node=>[node,node.textContent]);
  const button=document.getElementById('langSwitch');
  const t=(key,...args)=>{
    const entry=dict[lang]?.[key]??dict.en?.[key];
    return typeof entry==='function'?entry(...args):(entry??'');
  };
  function apply(){
    const chinese=lang==='zh';
    document.documentElement.lang=chinese?'zh-CN':'en';
    for(const [node,english] of labels)node.textContent=chinese?node.dataset.zh:english;
    button.textContent=chinese?'EN':'中文';
    button.lang=chinese?'en':'zh-CN';
    button.setAttribute('aria-label',chinese?'Switch to English':'切换到简体中文');
    if(onChange)onChange();
  }
  button.onclick=()=>{
    lang=lang==='zh'?'en':'zh';
    saveLang(lang);
    apply();
  };
  return {get lang(){return lang;},t,apply};
}
