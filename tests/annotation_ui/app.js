"use strict";
const $ = id => document.getElementById(id);
const token = new URLSearchParams(location.hash.slice(1)).get("token") || "";
const state = {cases:[], revisions:[], current:null, objectId:null, sourceHash:null,
    entries:[], polygon:[], live:null, tool:"polygon", dirty:false, zoom:1, ready:false, blob:null};
const canvas = $("overlay"), ctx = canvas.getContext("2d");
let repaintPending = false;
async function api(path, body) {
    const options = {headers:{"X-IPR-Token":token}};
    if (body !== undefined) {options.method="POST";options.headers["Content-Type"]="application/json";options.body=JSON.stringify(body);}
    const response = await fetch(path, options), data = await response.json();
    if (!response.ok) throw new Error(data.error || "Erreur locale");
    return data;
}
function status(text) {$("status").textContent=text;}
function dirty() {state.dirty=true;$("completed").checked=false;}
function tool(value) {
    state.tool=value;
    document.querySelectorAll("[data-tool]").forEach(b=>b.classList.toggle("active",b.dataset.tool===value));
    canvas.style.cursor=value==="pan"?"grab":"crosshair";
    $("instruction").textContent=value==="polygon"?"Cliquez autour de l'objet, puis Entrée pour remplir. Échap annule le contour en cours."
        :value==="positive"?"Cliquez à l'intérieur de l'objet à sélectionner."
        :value==="negative"?"Cliquez sur du fond à exclure."
        :value==="unknown"?"Peignez les bords dont l'appartenance est incertaine."
        :value==="pan"?"Faites glisser l'image pour naviguer. Les boutons règlent le zoom."
        :"Peignez le masque. Objet : vert ; bord incertain : orange ; effacer : fond.";
}
function zoom(value) {
    if (!state.ready) return;
    state.zoom=Math.max(.02,Math.min(4,value));
    $("surface").style.width=($("photo").naturalWidth*state.zoom)+"px";
    $("surface").style.height=($("photo").naturalHeight*state.zoom)+"px";
    $("zoomText").textContent=Math.round(state.zoom*100)+" %";
}
function fit() {zoom(Math.min($("viewport").clientWidth/$("photo").naturalWidth,$("viewport").clientHeight/$("photo").naturalHeight));}
function point(event) {
    const r=canvas.getBoundingClientRect();
    return [Math.max(0,Math.min(.999999,(event.clientX-r.left)/r.width)),Math.max(0,Math.min(.999999,(event.clientY-r.top)/r.height))];
}
function paintEntry(c, entry) {
    if (entry.kind==="click") return;
    const points=entry.points.map(p=>[p[0]*canvas.width,p[1]*canvas.height]);
    c.globalCompositeOperation=entry.label===0?"destination-out":"source-over";
    c.fillStyle=c.strokeStyle=entry.label===128?"#ffba43":"#39d990";
    c.beginPath(); c.moveTo(...points[0]);
    for (let i=1;i<points.length;i++) c.lineTo(...points[i]);
    if (entry.kind==="polygon") {c.closePath();c.fill();}
    else {c.lineWidth=2*entry.radius*Math.max(canvas.width,canvas.height);c.lineCap="round";c.lineJoin="round";
        if (points.length===1)c.lineTo(points[0][0]+.01,points[0][1]);c.stroke();}
}
function repaint() {
    if (repaintPending) return;
    repaintPending=true;
    requestAnimationFrame(()=>{
        repaintPending=false;ctx.clearRect(0,0,canvas.width,canvas.height);
        if (!state.ready) return;
        if ($("showMask").checked) {ctx.globalAlpha=1;
            for (const e of state.entries) paintEntry(ctx,e);
            if (state.live) paintEntry(ctx,state.live);
        }
        ctx.globalAlpha=1;ctx.globalCompositeOperation="source-over";
        const scale=1/state.zoom;
        ctx.lineWidth=2*scale;ctx.strokeStyle="white";
        if(state.polygon.length){ctx.beginPath();state.polygon.forEach((p,i)=>{const q=[p[0]*canvas.width,p[1]*canvas.height];if(i)ctx.lineTo(...q);else ctx.moveTo(...q);});ctx.stroke();}
        for(const e of state.entries.filter(e=>e.kind==="click")) {
            const [x,y]=e.points[0].map((v,i)=>v*(i?canvas.height:canvas.width));
            ctx.strokeStyle=e.label?"#fff":"#ff5f77";ctx.beginPath();ctx.arc(x,y,6*scale,0,2*Math.PI);ctx.stroke();
            ctx.beginPath();ctx.moveTo(x-4*scale,y);ctx.lineTo(x+4*scale,y);
            if(e.label){ctx.moveTo(x,y-4*scale);ctx.lineTo(x,y+4*scale);}ctx.stroke();
        }
    });
}
function finishPolygon() {
    if(state.polygon.length<3){status("Placez au moins trois points autour de l'objet.");return;}
    state.entries.push({kind:"polygon",label:255,points:state.polygon});state.polygon=[];dirty();repaint();
}
async function refreshRevisions() {
    state.revisions=await api("/api/revisions?id="+encodeURIComponent(state.current.id));
    const select=$("revisionSelect");select.replaceChildren(new Option("Nouvel objet",""));
    for(const r of state.revisions)select.add(new Option((r.name||"Sans nom")+(r.completed?" · terminé":" · brouillon"),r.object_id));
    select.value=state.objectId||"";
}
function resetObject() {state.objectId=null;state.entries=[];state.polygon=[];state.live=null;state.dirty=false;
    $("name").value="";$("completed").checked=false;$("revisionSelect").value="";tool("polygon");repaint();}
async function save(complete=$('completed').checked) {
    if(!state.current||!state.ready)return;
    if(state.saving)throw new Error("Sauvegarde déjà en cours.");
    if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant la sauvegarde.");
    state.saving=true;
    const controls=[...document.querySelectorAll("aside button,aside input,aside select")].map(e=>[e,e.disabled]);
    controls.forEach(([e])=>{e.disabled=true;});
    try {
        const result=await api("/api/save",{case_id:state.current.id,object_id:state.objectId,source_sha256:state.sourceHash,
            name:$("name").value,difficulty:$("difficulty").value,entries:state.entries,completed:complete});
        state.objectId=result.object_id;state.dirty=false;await refreshRevisions();
        status((result.completed?"Objet terminé":"Brouillon sauvegardé")+". Les originaux restent intacts.");
    } finally {state.saving=false;controls.forEach(([e,disabled])=>{e.disabled=disabled;});}
}
async function choosePhoto(id) {
    const previous=state.current?.id;
    try {
        if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant de changer de photo.");
        if(state.dirty)await save(false);
        state.ready=false;status("Ouverture de la photo…");
        const response=await fetch("/api/image?id="+encodeURIComponent(id),{headers:{"X-IPR-Token":token}});
        if(!response.ok){const error=await response.json();throw new Error(error.error);}
        const image=await response.blob();
        state.current=state.cases.find(c=>c.id===id);state.sourceHash=response.headers.get("X-IPR-Source-Sha256");
        if(state.blob)URL.revokeObjectURL(state.blob);
        state.blob=URL.createObjectURL(image);
        $("photo").src=state.blob;await $("photo").decode();
        canvas.width=$("photo").naturalWidth;canvas.height=$("photo").naturalHeight;
        $("metadata").textContent=state.current.file+" · "+(state.current.camera||"Boîtier inconnu")+" · "+(state.current.session||"Séance inconnue")+" · "+state.current.split;
        state.ready=true;resetObject();await refreshRevisions();fit();status("Photo prête. Nommez précisément l'objet puis tracez son contour.");
    } catch(error) {$("caseSelect").value=previous||"";status(error.message);}
}
canvas.addEventListener("pointerdown",event=>{
    if(!state.ready||state.saving||event.button!==0)return;
    canvas.setPointerCapture(event.pointerId);
    if(state.tool==="pan"){state.pan={x:event.clientX,y:event.clientY,left:$("viewport").scrollLeft,top:$("viewport").scrollTop};return;}
    const p=point(event);
    if(state.tool==="polygon"){state.polygon.push(p);repaint();return;}
    if(state.tool==="positive"||state.tool==="negative") {
        state.entries.push({kind:"click",label:state.tool==="positive"?1:0,points:[p]});dirty();repaint();return;
    }
    state.live={kind:"brush",label:state.tool==="unknown"?128:state.tool==="background"?0:255,
        radius:Number($("radius").value)/100,points:[p]};repaint();
});
canvas.addEventListener("pointermove",event=>{
    if(state.pan){$("viewport").scrollLeft=state.pan.left+state.pan.x-event.clientX;$("viewport").scrollTop=state.pan.top+state.pan.y-event.clientY;}
    else if(state.live){state.live.points.push(point(event));repaint();}
});
function release(){if(state.live){state.entries.push(state.live);state.live=null;dirty();repaint();}state.pan=null;}
canvas.addEventListener("pointerup",release);
canvas.addEventListener("pointercancel",()=>{state.live=null;state.pan=null;repaint();});
document.querySelectorAll("[data-tool]").forEach(b=>b.onclick=()=>tool(b.dataset.tool));
$("closePolygon").onclick=finishPolygon;
$("undo").onclick=()=>{if(state.polygon.length)state.polygon.pop();else{state.entries.pop();dirty();}repaint();};
$("fit").onclick=fit;$("actual").onclick=()=>zoom(1);$("zoomIn").onclick=()=>zoom(state.zoom*1.4);$("zoomOut").onclick=()=>zoom(state.zoom/1.4);
$("showMask").onchange=repaint;
$("radius").oninput=()=>{$("radiusValue").textContent=$("radius").value+" %";};
$("name").oninput=dirty;$("difficulty").onchange=dirty;
$("completed").onchange=()=>{state.dirty=true;};
$("save").onclick=()=>save().catch(e=>status(e.message));
$("caseSelect").onchange=()=>choosePhoto($("caseSelect").value);
$("revisionSelect").onchange=async()=>{
    const id=$("revisionSelect").value;
    try{if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant de changer d'objet.");
        if(state.dirty)await save(false);
        const r=state.revisions.find(r=>r.object_id===id);
        if(!r){resetObject();return;}
        state.objectId=r.object_id;state.entries=r.entries;state.polygon=[];state.live=null;state.dirty=false;
        $("name").value=r.name;$("difficulty").value=r.difficulty;$("completed").checked=r.completed;
        $("revisionSelect").value=id;repaint();status("Révision rechargée. Aucun modèle n'est affiché.");
    }catch(e){$("revisionSelect").value=state.objectId||"";status(e.message);}
};
async function exportSubset(split){try{if(state.dirty)await save();const r=await api("/api/export",{split});status("Manifeste exporté : "+r.path);}catch(e){status(e.message);}}
$("export").onclick=()=>exportSubset("development");
$("exportReserve").onclick=()=>exportSubset("reserve");
window.addEventListener("keydown",event=>{
    if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==="s"){event.preventDefault();$("save").click();return;}
    if(state.saving){event.preventDefault();return;}
    if(["INPUT","SELECT","TEXTAREA"].includes(document.activeElement.tagName))return;
    if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==="z"){event.preventDefault();$("undo").click();}
    else if(event.key==="Enter"&&state.polygon.length){event.preventDefault();finishPolygon();}
    else if(event.key==="Escape"){state.polygon=[];state.live=null;repaint();}
    else {const selected={f:"foreground",b:"background",u:"unknown",g:"polygon",p:"positive",n:"negative",v:"pan"}[event.key.toLowerCase()];if(selected)tool(selected);}
});
window.addEventListener("beforeunload",event=>{if(state.dirty||state.polygon.length){event.preventDefault();event.returnValue="";}});
api("/api/catalog").then(data=>{state.cases=data.cases;
    $("caseSelect").add(new Option("Choisir une photo…",""));
    for(const c of data.cases)$("caseSelect").add(new Option(c.file+" · "+c.split,c.id));
    status("Prêt. Les annotations sont conservées dans "+data.output);tool("polygon");
}).catch(e=>status(e.message));
