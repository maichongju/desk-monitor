/* Shared by every mockup page: icons, weather glyphs, scaling to fit, Real size switch. */
var IC={
 air:'<path d="M5 19C5 10 10 5 19 5c0 9-5 14-14 14zM5 19l8-8"/>',
 wifi:'<path d="M3 9a13 13 0 0 1 18 0M6 12.5a8.5 8.5 0 0 1 12 0M9 16a4 4 0 0 1 6 0"/><circle cx="12" cy="19.2" r="1" fill="currentColor"/>',
 pc:'<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M9 20h6M12 16v4"/>',
 sd:'<path d="M7 3h8l4 4v12a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z"/><path d="M9 7v3M12 7v3M15 8v2"/>',
 gear:'<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 0 1 0 2.83 2 2 0 0 1-2.83 0l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-2 2 2 2 0 0 1-2-2v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 0 1-2.83 0 2 2 0 0 1 0-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1-2-2 2 2 0 0 1 2-2h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 0 1 0-2.83 2 2 0 0 1 2.83 0l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 2-2 2 2 0 0 1 2 2v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 0 1 2.83 0 2 2 0 0 1 0 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 2 2 2 2 0 0 1-2 2h-.09a1.65 1.65 0 0 0-1.51 1z"/>',
 bright:'<circle cx="12" cy="12" r="3.2"/><path d="M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M18.7 5.3l-2.1 2.1M7.4 16.6l-2.1 2.1"/>',
 bdim:'<circle cx="12" cy="12" r="3.2"/>',
 cpu:'<rect x="6" y="6" width="12" height="12" rx="2"/><rect x="9.5" y="9.5" width="5" height="5" rx="1"/><path d="M9 2.5v3M15 2.5v3M9 18.5v3M15 18.5v3M2.5 9h3M2.5 15h3M18.5 9h3M18.5 15h3"/>',
 gpu:'<rect x="2.5" y="6" width="19" height="11" rx="2"/><circle cx="9" cy="11.5" r="3"/><path d="M16 9.5h3M16 13.5h3M5 20h14"/>',
 mem:'<rect x="2.5" y="7" width="19" height="9" rx="1.5"/><path d="M6 10v3M10 10v3M14 10v3M18 10v3M6 16v3M10 16v3M14 16v3M18 16v3"/>',
 net:'<path d="M7 17V7M4 10l3-3 3 3M17 7v10M14 14l3 3 3-3"/>',
 down:'<path d="M12 4v14M6 12l6 6 6-6"/>',
 upl:'<path d="M12 20V6M6 12l6-6 6 6"/>',
 temp:'<path d="M10 14.5V5a2 2 0 0 1 4 0v9.5a4 4 0 1 1-4 0z"/>',
 pin:'<path d="M12 21s7-6.2 7-11.5a7 7 0 0 0-14 0C5 14.8 12 21 12 21z"/><circle cx="12" cy="9.5" r="2.5"/>',
 drop:'<path d="M12 3s6 6.5 6 11a6 6 0 0 1-12 0c0-4.5 6-11 6-11z"/>',
 aup:'<path d="M12 5l8 12H4z" fill="currentColor" stroke="none"/>',
 adn:'<path d="M12 19L4 7h16z" fill="currentColor" stroke="none"/>',
 sunuv:'<circle cx="12" cy="12" r="4"/><path d="M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M18.7 5.3l-2.1 2.1M7.4 16.6l-2.1 2.1"/>',
 wind:'<path d="M3 9h11a3 3 0 1 0-3-3M3 15h15a3 3 0 1 1-3 3M3 12h8"/>',
 sunrise:'<path d="M3 19h18M7 19a5 5 0 0 1 10 0M12 4v6M9.5 6.5L12 4l2.5 2.5"/>',
 sunset:'<path d="M3 19h18M7 19a5 5 0 0 1 10 0M12 4v6M9.5 7.5L12 10l2.5-2.5"/>',
 moonrise:'<path d="M3 20h18M14 16a5.5 5.5 0 1 1-6-8.5 4.2 4.2 0 0 0 6 8.5zM19 12V6M16.5 8.5L19 6l2.5 2.5"/>',
 moonset:'<path d="M3 20h18M14 16a5.5 5.5 0 1 1-6-8.5 4.2 4.2 0 0 0 6 8.5zM19 6v6M16.5 9.5L19 12l2.5-2.5"/>',
 clock:'<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
 bell:'<path d="M6 17V11a6 6 0 0 1 12 0v6l2 2H4zM10 21h4"/>',
 check:'<path d="M5 12l5 5 9-10"/>',
 back:'<path d="M15 5l-7 7 7 7"/>',
 chev:'<path d="M9 5l7 7-7 7"/>',
 theme:'<circle cx="12" cy="12" r="8.5"/><path d="M12 3.5v17a8.5 8.5 0 0 0 0-17z" fill="currentColor"/>',
 pages:'<rect x="3.5" y="6" width="7" height="12" rx="1.5"/><rect x="13.5" y="6" width="7" height="12" rx="1.5"/>',
 info:'<circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7.5v.5"/>',
 reload:'<path d="M20 12a8 8 0 1 1-2.6-5.9M20 4v5h-5"/>',
 font:'<path d="M5 19L12 5l7 14M8 14.5h8"/>',
 sdx:'<path d="M7 3h7l4 4v14H7zM4 4l16 16"/>',
 lock:'<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>',
 eye:'<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>',
 eyex:'<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/><path d="M4 4l16 16"/>',
 bksp:'<path d="M9 5h11v14H9l-6-7z"/><path d="M12.5 9.5l5 5M17.5 9.5l-5 5"/>',
 shift:'<path d="M12 4l8 9h-5v7H9v-7H4z"/>',
 plus:'<path d="M12 5v14M5 12h14"/>',
 close:'<path d="M6 6l12 12M18 6L6 18"/>',
 moon:'<path d="M20 14.5A8.5 8.5 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z"/>',
 home:'<path d="M4 11l8-7 8 7M6 9.5V20h12V9.5"/>',
 trend:'<path d="M3 17l6-6 4 4 8-8M15 7h6v6"/>',
 disk:'<ellipse cx="12" cy="6" rx="8" ry="3"/><path d="M4 6v12c0 1.7 3.6 3 8 3s8-1.3 8-3V6M4 12c0 1.7 3.6 3 8 3s8-1.3 8-3"/>',
 fan:'<circle cx="12" cy="12" r="1.8"/><path d="M12 10.2C12 6 10 3.5 7.5 4.5 5.5 5.5 7 9 10.3 10.8M13.8 12c4.2 0 6.7 2 5.7 4.5-1 2-4.5.5-6.3-2.8M12 13.8c0 4.2 2 6.7 4.5 5.7 2-1 .5-4.5-2.8-6.3M10.2 12c-4.2 0-6.7-2-5.7-4.5 1-2 4.5-.5 6.3 2.8"/>',
 power:'<path d="M13 3L5 14h6l-1 7 8-11h-6z"/>',
 ping:'<path d="M3 12h4l2-6 4 12 2-6h6"/>',
 speed:'<path d="M4 17a8 8 0 1 1 16 0M12 17l4-5"/>',
 plane:'<path d="M12 2.5l1.6 6.5 7.9 4v2l-7.9-2.2-.5 5.2 2.4 1.8v1.4L12 20.4l-3.5 1.1v-1.4l2.4-1.8-.5-5.2L2.5 15v-2l7.9-4z"/>',
 vram:'<rect x="2.5" y="6" width="19" height="11" rx="2"/><path d="M6 9.5v4M10 9.5v4M14 9.5v4M18 9.5v4M5 20h14"/>',
 printer:'<path d="M4 3h16v18H4z"/><path d="M9 7h6v3l-3 3-3-3z"/><path d="M7 18h10"/>',
 bambu:'<path style="fill:currentColor;stroke:none" d="M12.662 24V8.959l8.535 3.369V24zm-9.859-.003v-7.521l8.534-3.371-.001 10.892zM2.803 0h8.533l.001 11.672-8.534 3.369zm9.859 0h8.535v10.892l-8.535-3.371z"/>',
 nozzle:'<path d="M8 4h8v5l-4 5-4-5z"/><path d="M12 17v3"/>',
 bed:'<path d="M3 14h18v4H3z"/><path d="M8 10V6M12 10V6M16 10V6"/>',
 warn:'<path d="M12 3.5l9.5 16.5h-19z"/><path d="M12 10v4.5M12 17.2v.3"/>'

};
function ic(n){return '<svg viewBox="0 0 24 24">'+IC[n]+'</svg>'}

/* weather glyphs, style A (layered flat), viewBox 64 */
var CP='M22 50A8 8 0 0 1 21 34.06A11 11 0 0 1 42.83 32.09A9 9 0 1 1 44 50Z';
var MOON='M38 10a22 22 0 1 0 16 36A18 18 0 0 1 38 10z';
function T(dx,dy,s){return 'translate('+dx+' '+dy+') scale('+s+')'}
function rays(cx,cy,r,rl,sw,col,cap){var o='';for(var i=0;i<8;i++){var a=i*Math.PI/4;o+='<line x1="'+(cx+Math.cos(a)*(r+5)).toFixed(1)+'" y1="'+(cy+Math.sin(a)*(r+5)).toFixed(1)+'" x2="'+(cx+Math.cos(a)*(r+5+rl)).toFixed(1)+'" y2="'+(cy+Math.sin(a)*(r+5+rl)).toFixed(1)+'"/>'}
  return '<g class="spin" style="transform-origin:'+cx+'px '+cy+'px" stroke="'+col+'" stroke-width="'+sw+'" stroke-linecap="'+(cap||'round')+'">'+o+'</g>'}
function org(cx,cy){return 'style="transform-origin:'+cx+'px '+cy+'px"'}

var A={
 cloud:function(t,cls,dx,dy,s){var c={l:['#E1E7F5','#A4AFCB'],m:['#B5BFD8','#7F8AA8'],d:['#8D98B6','#657090']}[t];
  return '<g><g transform="'+T(dx,dy,s)+'"><path transform="translate(14 -6) scale(.7)" fill="'+c[1]+'" d="'+CP+'"/><path fill="'+c[0]+'" d="'+CP+'"/></g></g>'},
 sun:function(cx,cy,r,rl){return rays(cx,cy,r,rl,3.2,'#F2B84B')+'<g class="pulse" '+org(cx,cy)+'><circle cx="'+cx+'" cy="'+cy+'" r="'+r+'" fill="#F2B84B"/><circle cx="'+cx+'" cy="'+cy+'" r="'+(r*.6)+'" fill="#F8CF7A"/></g>'},
 moon:function(tx,ty,s){return '<g transform="'+T(tx,ty,s)+'"><path fill="#DCE2F5" d="'+MOON+'"/><circle cx="36" cy="26" r="2.6" fill="#C3CBE6"/><circle cx="42" cy="36" r="1.8" fill="#C3CBE6"/></g>'},
 star:function(x,y,r,c){return '<circle class="twk '+c+'" cx="'+x+'" cy="'+y+'" r="'+r+'" fill="#E9ECF5"/>'},
 drop:function(x,y,l,c,w){return '<line class="fall '+c+'" x1="'+x+'" y1="'+y+'" x2="'+(x-l*.35)+'" y2="'+(y+l)+'" stroke="#5CD6D0" stroke-width="'+w+'" stroke-linecap="round"/>'},
 flake:function(x,y,c){return '<circle class="snowf '+c+'" cx="'+x+'" cy="'+y+'" r="2.4" fill="#E9ECF5"/>'},
 bolt:function(dy){return '<polygon class="bolt" transform="translate(0 '+dy+')" fill="#F2B84B" points="35,40 27,52 33,52 29,62 41,48 34,48"/>'},
 fog:function(x1,x2,y,d){return '<line class="drift" style="animation-delay:'+d+'s" x1="'+x1+'" y1="'+y+'" x2="'+x2+'" y2="'+y+'" stroke="#8E96B0" stroke-width="3.2" stroke-linecap="round"/>'}
};
function glyph(S,n){
 var w=3;
 switch(n){
 case 'sun':return S.sun(32,32,11,7);
 case 'moon':return S.moon(0,0,1)+S.star(50,16,1.8,'')+S.star(56,30,1.4,'b');
 case 'partly':return S.sun(23,23,9,6)+S.cloud('l','drift',8,8,.85);
 case 'partlynight':return S.moon(-3,-3,.6)+S.star(46,14,1.6,'')+S.cloud('m','drift',8,8,.85);
 case 'cloud':return S.cloud('l','drift',-8,-8,1.2);
 case 'fog':return S.cloud('m','drift',0,-9,1)+S.fog(14,50,48,0)+S.fog(20,54,55,-2);
 case 'drizzle':return S.cloud('m','drift',0,-6,1)+S.drop(22,50,3,'',2.2)+S.drop(30,50,3,'b',2.2)+S.drop(38,50,3,'c',2.2)+S.drop(46,50,3,'b',2.2);
 case 'rain':return S.cloud('m','drift',0,-6,1)+S.drop(24,48,6,'',w)+S.drop(34,48,6,'b',w)+S.drop(44,48,6,'c',w);
 case 'storm':return S.cloud('d','drift',0,-10,1)+S.bolt(0);
 case 'snow':return S.cloud('m','drift',0,-6,1)+S.flake(23,50,'')+S.flake(33,50,'b')+S.flake(43,50,'c');
 case 'sleet':return S.cloud('m','drift',0,-6,1)+S.drop(26,48,6,'',w)+S.drop(42,48,6,'c',w)+S.flake(34,50,'b');
 }}
var W={};['sun','moon','partly','partlynight','cloud','fog','drizzle','rain','storm','snow','sleet'].forEach(function(n){W[n]=function(){return glyph(A,n)}});
function wxs(n,sz){return '<span class="wx still" style="width:'+sz+'px;height:'+sz+'px"><svg viewBox="0 0 64 64">'+W[n]()+'</svg></span>'}

function spark(pts,col,vb){return '<svg viewBox="0 0 '+vb+' 30" width="100%"><polyline points="'+pts+'" fill="none" stroke="'+col+'" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"/></svg>'}

/* make every glyph occupy the same visual box: scale the artwork so its longest side is 46 and centre it */
function normGlyphs(){document.querySelectorAll('.wx svg').forEach(function(svg){if(svg.dataset.n)return;var ns='http://www.w3.org/2000/svg',g=document.createElementNS(ns,'g');while(svg.firstChild)g.appendChild(svg.firstChild);svg.appendChild(g);var b=g.getBBox();if(!b.width)return;var st=!!svg.closest('.still'),ex=(!st&&g.querySelector('.fall,.snowf'))?7:0,bw=b.width+(st?0:5),bh=b.height+ex,k=(st?58:46)/Math.max(bw,bh);b={x:b.x-(st?0:2.5),y:b.y,width:bw,height:bh};g.setAttribute('transform','translate('+(32-(b.x+b.width/2)*k).toFixed(2)+' '+(32-(b.y+b.height/2)*k).toFixed(2)+') scale('+k.toFixed(4)+')');svg.dataset.n=1})}

function mockInit(){
document.querySelectorAll('[data-i]').forEach(function(e){e.innerHTML=ic(e.dataset.i)});
document.querySelectorAll('[data-w]').forEach(function(e){e.innerHTML='<svg viewBox="0 0 64 64">'+W[e.dataset.w]()+'</svg>'});
normGlyphs();
var REAL=false;function fit(){document.querySelectorAll('.wrap').forEach(function(w){w.style.width=REAL?'563px':'';w.style.margin='0 auto';var s=w.clientWidth/1280;var c=w.querySelector('.scr');c.style.transform='scale('+s+')';w.style.height=(452*s)+'px';});}
addEventListener('resize',fit);fit();
var b=document.createElement('button');b.id='rs';b.textContent='Real size: off';b.onclick=function(){REAL=!REAL;b.textContent='Real size: '+(REAL?'on':'off');fit()};document.body.appendChild(b);
}
