// Run node build.cjs to regenerate the self-contained preview and individual SVGs.
const {designs,art}=require('./pairs.js'),fs=require('fs');
process.chdir(__dirname);
const src=fs.readFileSync('../sigil.html','utf8');
const fonts=JSON.parse(src.match(/^const fonts=(.*);/m)[1]);
delete fonts.Body;delete fonts.Hero;
const txt=src.slice(src.indexOf('function txt('),src.indexOf('function icon('));
const template=fs.readFileSync('gallery.template','utf8');
fs.writeFileSync('index.html',template.replace('/* DATA */',()=>fs.readFileSync('pairs.js','utf8')+'\nconst fonts='+JSON.stringify(fonts)+';\n'+txt));
fs.mkdirSync('svg',{recursive:true});
designs.forEach((d,i)=>['mark','mini','pet'].forEach(kind=>fs.writeFileSync('svg/'+String(i+1).padStart(2,'0')+'-'+d.id+'-'+kind+'.svg',art(i,kind))));
