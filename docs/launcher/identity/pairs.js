// Each symbol and companion uses a 100-unit square. Mini marks are hand-hinted for 16 × 12.
const path=(d,attrs='')=>'<path d="'+d+'" '+attrs+'/>';
const pair=s=>s+'<g transform="translate(100 0) scale(-1 1)">'+s+'</g>';
const dot=(x,y,r)=>'<circle cx="'+x+'" cy="'+y+'" r="'+r+'"/>';
const box=(x,y,w,h,r=0)=>'<rect x="'+x+'" y="'+y+'" width="'+w+'" height="'+h+'" rx="'+r+'"/>';
const shine=(x,y,w,h=w)=>'<g transform="translate('+x+' '+y+') scale('+w+' '+h+')">'+path('M0 -1Q.1 -.11 1 0Q.1 .11 0 1Q-.1 .11 -1 0Q-.1 -.11 0 -1Z')+'</g>';
const eyes=(x,y,w=6,h=12,r=3)=>pair(box(x-w/2,y-h/2,w,h,r));
const line=(d,w)=>path(d,'fill="none" stroke="currentColor" stroke-width="'+w+'" stroke-linecap="round" stroke-linejoin="round"');
const halo=(x,y,w,h,b,a=0)=>'<ellipse cx="'+x+'" cy="'+y+'" rx="'+w+'" ry="'+h+'" stroke="currentColor" stroke-width="'+b+'" fill="none" transform="rotate('+a+' '+x+' '+y+')"/>';
const designs=[
{
 id:'thorn',name:'Thorn',ru:'Шип',note:'Два шипа образуют букву H. У кота тот же изгиб повторяется на кончиках ушей.',
 mark:pair(path('M2 9Q30 19 40 41L50 42V56L39 57Q28 68 23 92Q16 74 22 58L6 64L24 45Q20 26 2 9Z M29 10Q27 26 46 35Q39 23 29 10Z')),
 pet:pair(path('M21 51Q12 40 14 25L5 29Q15 16 15 6Q22 24 50 30L41 40Z'))+box(11,30,78,56,24)+pair(box(22,72,17,21,8)),
 face:eyes(36,54,6,12)+box(46,68,8,3,1.5),
 mini:[0x8001,0xc183,0xe3c7,0x77ee,0x3ffc,0x1ff8,0x3ffc,0x7c3e,0x9819,0x1818,0x300c,0x2004]
},
{
 id:'orbit',name:'Orbit',ru:'Орбита',note:'Наклонное кольцо проходит сквозь зрачок. В меню один большой глаз следит за выбором.',
 mark:halo(50,50,45,13,7,-32)+dot(50,50,30)+dot(74,13,5),
 cut:dot(50,50,11),
 pet:halo(50,54,49,12,5,-29)+dot(50,54,34)+dot(74,11,5),
 face:dot(50,54,18)+'<g fill="currentColor">'+dot(55,53,10)+'</g>'+dot(58,49,3),
 mini:[0x0008,0x0001,0x07c7,0x0ffe,0x1e7c,0x3c3c,0x3c3c,0x3e78,0x7ff0,0xe3e0,0x8000,0]
},
{
 id:'trio',name:'Trio',ru:'Трио',note:'Три головы сведены к одному трезубцу. По бокам у агента выглядывают два маленьких спутника.',
 mark:pair(path('M50 4L38 30L43 26V56Q28 51 24 32L31 36L5 10Q4 45 21 57L11 55Q19 67 41 71L50 96Z')),
 pet:pair(path('M39 54Q31 34 8 30L11 41Q2 46 3 58Q3 72 24 76L36 86Z'))+box(26,22,48,66,23)+path('M32 36L50 8L68 36Z')+pair(box(29,77,14,16,7)),
 face:eyes(41,49,5,11)+pair(dot(16,54,3)+dot(24,54,2.4))+box(47,62,6,3,1.5),
 mini:[0x0180,0x83c1,0xc3c3,0xe187,0x6186,0x718e,0x3dbc,0x1ff8,0x07e0,0x03c0,0x0180,0x0180]
},
{
 id:'moth',name:'Moth',ru:'Мотылёк',note:'Симметричный сигил с острыми крыльями. Маленький мотылёк сохраняет их форму даже в силуэте.',
 mark:pair(path('M1 14Q23 19 43 41Q34 25 36 11L50 40V55Q20 55 12 41L24 43Q9 35 1 14Z M44 58Q21 55 9 74L28 66L19 91Q40 77 44 58Z'))+shine(50,54,9,42),
 pet:pair(path('M41 47Q22 26 2 24Q4 50 21 56L10 57Q15 76 41 75Z M32 73L23 92L46 79Z')+line('M47 36Q43 21 31 16',3)+dot(30,15,4))+box(31,32,38,53,19),
 face:eyes(42,54,5,10),detail:pair(path('M10 33L26 43L20 43Z')),
 mini:[0,0x8421,0xc663,0xf3cf,0x7ffe,0x3ffc,0x07e0,0x1ff8,0x3bdc,0x718e,0x2184,0x0180]
},
{
 id:'pulse',name:'Pulse',ru:'Импульс',note:'Один излом сигнала превращается в пару длинных ушей. Наклон задаёт характер даже в статике.',
 mark:path('M2 56H16L38 13H56L47 50L65 23H83L75 56H98L92 68H57L63 47L41 84H23L32 48L22 68H2Z'),
 pet:path('M17 56L37 12Q40 5 48 7Q56 9 52 21L44 46L67 14Q72 8 79 12Q86 16 79 28L64 54Z')+box(12,40,72,47,21)+box(15,76,19,15,7)+box(56,76,19,15,7),
 face:path('M34 56H41L37 68H30Z M56 56H63L59 68H52Z')+box(42,73,6,2,1),
 mini:[0,0x0700,0x071c,0x0f3c,0x1f78,0x1b78,0x33d8,0x73df,0xe79f,0x0700,0x0600,0]
},
{
 id:'nova',name:'Nova',ru:'Искра',note:'Вытянутая четырёхлучевая звезда и её маленькая копия. У духа искра остаётся на лбу.',
 mark:shine(46,52,44,46)+shine(78,22,17,18),
 cut:path('M46 35L51 52L46 69L41 52Z'),
 pet:path('M61 6Q54 22 70 34C104 58 79 90 53 89Q41 89 33 85L15 91L21 76C8 49 25 36 38 29Q54 21 61 6Z')+shine(81,19,10,12),
 face:eyes(38,62,6,9),detail:shine(50,42,8,11),
 mini:[0x0108,0x011c,0x0308,0x0380,0x07c0,0x1ff0,0xfffe,0x1ff0,0x07c0,0x0380,0x0100,0x0100]
},
{
 id:'byte',name:'Byte',ru:'Байт',note:'Буква H из крупных пикселей. Краб с квадратными клешнями и глазами хорошо читается без сглаживания.',
 mark:path('M10 10H30V20H40V40H60V20H70V10H90V40H80V60H90V90H70V80H60V60H40V80H30V90H10V60H20V40H10Z'),
 pet:path('M15 40H25V30H35V20H25V10H35V20H45V30H55V20H65V10H75V20H65V30H75V40H85V65H75V75H65V85H75V95H55V75H45V95H25V85H35V75H25V65H15Z')+pair(path('M0 39H6V48H10V39H16V58H0Z')),
 face:eyes(36,52,8,12,0)+box(46,61,8,4),
 mini:[0xc003,0xe007,0xf00f,0x700e,0x7ffe,0x3ffc,0x3ffc,0x7ffe,0x700e,0xf00f,0xe007,0xc003]
},
{
 id:'veil',name:'Veil',ru:'Скат',note:'Ромб с разрезом и длинным остриём. У ската та же линия складывается в маску с прищуром.',
 mark:pair(path('M50 6L34 27L41 37Q22 29 1 32L29 53L21 52L42 68L50 95V54L22 38L50 46Z')),
 pet:path('M50 94Q48 74 31 71Q14 68 2 43Q19 43 29 30Q44 11 50 9Q56 11 71 30Q81 43 98 43Q86 68 69 71Q52 74 50 94Z'),
 face:pair(path('M22 42L44 50L43 56Q30 56 22 42Z')),detail:path('M50 25L54 33L50 40L46 33Z'),
 mini:[0x0180,0x03c0,0x0660,0x8181,0xf00f,0x7ffe,0x3ffc,0x0ff0,0x07e0,0x03c0,0x0180,0x0180]
},
{
 id:'coil',name:'Coil',ru:'Виток',note:'Закрученный хвост образует букву S. У змейки этот виток служит опорой для головы.',
 mark:path('M91 34C89 12 60 4 38 12C14 21 5 41 16 58C24 71 45 70 54 62Q30 63 31 45C32 29 57 21 69 31L55 43Q82 51 91 34Z M9 66C11 88 40 96 62 88C86 79 95 59 84 42C76 29 55 30 46 38Q70 37 69 55C68 71 43 79 31 69L45 57Q18 49 9 66Z'),
 pet:path('M37 43C65 66 1 54 9 78C14 94 62 96 81 82Q95 72 88 53Q82 71 61 66Q74 58 69 44Z')+path('M16 33Q17 9 51 9Q82 9 82 35Q82 54 51 54Q13 54 16 33Z'),
 face:eyes(34,31,6,10),detail:path('M44 69C18 70 21 85 56 82Q77 80 81 70Q73 79 46 77Q30 76 44 69Z')+path('M44 41H48V48L53 54L46 51L39 54L44 48Z'),
 mini:[0x07e0,0x1ff8,0x381c,0x701e,0x63fc,0x6780,0x01e6,0x3fc6,0x780e,0x381c,0x1ff8,0x07e0]
},
{
 id:'echo',name:'Echo',ru:'Эхо',note:'Две мягкие скобки и точка между ними. У агента скобки становятся наушниками, а точка — индикатором.',
 mark:pair(path('M41 12C0 12 0 88 41 88V68C25 68 25 32 41 32Z'))+dot(50,50,10),
 pet:halo(50,49,32,34,6)+box(20,29,60,55,23)+pair(box(5,42,11,30,5)+box(27,75,15,16,7))+dot(50,6,5),
 face:eyes(38,54,6,12)+dot(50,66,2.5),
 mini:[0x1c38,0x381c,0x700e,0x6006,0x6186,0x63c6,0x63c6,0x6186,0x6006,0x700e,0x381c,0x1c38]
}
];

function art(i,kind,ink='#233DF0',eye='#FFFFFF',dy=0){
 const d=designs[i],mini=kind==='mini',size=mini?'16 12':'100 100';
 let body;
 if(mini){
   let pixels='';
   d.mini.forEach((v,y)=>{for(let x=0;x<16;x++)if(v&(32768>>x))pixels+='M'+x+' '+y+'h1v1h-1Z'});
   body=path(pixels);
 }else if(kind==='mark'){
   const key='mask-'+d.id;
   body=d.cut?'<defs><mask id="'+key+'"><rect width="100" height="100" fill="white"/><g fill="black">'+d.cut+'</g></mask></defs><g mask="url(#'+key+')">'+d.mark+'</g>':d.mark;
 }else body=d.pet+'<g fill="'+eye+'">'+(d.detail||'')+'<g transform="translate(0 '+dy+')">'+d.face+'</g></g>';
 return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 '+size+'" color="'+ink+'" fill="'+ink+'"'+(mini?' width="16" height="12" shape-rendering="crispEdges"':' width="256" height="256"')+'><title>Krax / '+d.name+' / '+kind+'</title>'+body+'</svg>';
}
if(typeof module!=='undefined')module.exports={designs,art};
