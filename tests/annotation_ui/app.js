"use strict";
const $ = id => document.getElementById(id);
const token = new URLSearchParams(location.hash.slice(1)).get("token") || "";
const state = {cases:[], revisions:[], current:null, objectId:null, sourceHash:null,
    entries:[], polygon:[], live:null, tool:"polygon", dirty:false, zoom:1, ready:false, blob:null,
    corpus:false, seedId:null, seedImage:null, loading:false, guideUndo:[]};
const canvas = $("overlay"), ctx = canvas.getContext("2d");
let repaintPending = false;
let guidanceEntries=null,guidanceSignature=null;
async function localRequest(path, options={}, format="json") {
    const controller=new AbortController();
    const timer=setTimeout(()=>controller.abort(),30000);
    try {
        const response=await fetch(path,{...options,signal:controller.signal});
        const data=await (format==="blob"&&response.ok?response.blob():response.json());
        if(!response.ok)throw new Error(data.error||"Erreur locale");
        return {response,data};
    } catch(error) {
        if(controller.signal.aborted)throw new Error("Délai du serveur dépassé. Le tracé reste dans cette page. Vérifiez la dernière révision avant de réessayer la sauvegarde.");
        throw error;
    } finally {clearTimeout(timer);}
}
async function api(path, body) {
    const options={headers:{"X-IPR-Token":token}};
    if(body!==undefined){options.method="POST";options.headers["Content-Type"]="application/json";options.body=JSON.stringify(body);}
    return (await localRequest(path,options)).data;
}
function status(text) {$("status").textContent=text;}
function dirty() {state.dirty=true;$("completed").checked=false;
    if(state.corpus){$("corpusStatus").value="draft";$("humanVerified").checked=false;$("photoConfirmed").checked=false;}}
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
function refreshGuidanceList() {
    const guides=state.entries.map((entry,index)=>({entry,index})).filter(g=>g.entry.kind==="click");
    const signature=JSON.stringify(guides.map(g=>[g.index,g.entry.label,g.entry.points]));
    if(guidanceEntries===state.entries&&guidanceSignature===signature)return;
    guidanceEntries=state.entries;guidanceSignature=signature;
    const list=$("guidanceList");list.replaceChildren();
    if(!guides.length){list.textContent="Aucun clic de guidage.";return;}
    guides.forEach(({entry,index},number)=>{
        const row=document.createElement("div"),label=document.createElement("span"),remove=document.createElement("button");
        row.className="guidance-row";
        const kind=entry.label?"positif":"négatif";
        label.textContent="Clic "+kind+" "+(number+1)+" · x "+(entry.points[0][0]*100).toFixed(1)+" %, y "+(entry.points[0][1]*100).toFixed(1)+" %";
        remove.textContent="Retirer";remove.setAttribute("aria-label","Retirer le clic "+kind+" "+(number+1));
        remove.onclick=()=>{
            if(state.loading||state.saving||state.entries[index]!==entry)return;
            state.entries.splice(index,1);state.guideUndo.push({entry,index,entries:state.entries,length:state.entries.length});dirty();repaint();
            status("Clic de guidage retiré. Le contour est inchangé ; sauvegardez puis confirmez sa relecture si terminé.");
        };
        row.append(label,remove);list.append(row);
    });
}
function repaint() {
    refreshGuidanceList();
    if (repaintPending) return;
    repaintPending=true;
    requestAnimationFrame(()=>{
        repaintPending=false;ctx.clearRect(0,0,canvas.width,canvas.height);
        if (!state.ready) return;
        if ($("showMask").checked) {ctx.globalAlpha=1;
            ctx.globalCompositeOperation="source-over";
            if(state.seedImage)ctx.drawImage(state.seedImage,0,0,canvas.width,canvas.height);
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
    for(const r of state.revisions)select.add(new Option((r.name||"Sans nom")+" · r"+r.revision+(r.status==="preannotated_ai"?" · IA à relire":r.completed?" · terminé":" · brouillon"),r.object_id));
    select.value=state.objectId||"";
    if(state.corpus){
        $("subjectChoices").replaceChildren();
        for(const r of state.revisions.filter(r=>r.status==="reviewed")){
            const label=document.createElement("label"),input=document.createElement("input");
            label.className="check";input.type="checkbox";input.value=r.object_id;
            label.append(input,document.createTextNode(r.name));$("subjectChoices").append(label);
        }
        $("photoConfirmed").checked=false;
    }
}
function resetObject() {state.objectId=null;state.entries=[];state.guideUndo=[];state.polygon=[];state.live=null;state.dirty=false;
    state.seedId=null;state.seedImage=null;
    $("name").value="";$("completed").checked=false;$("revisionSelect").value="";
    if(state.corpus){$("extent").value="";$("category").value="unclassified";$("corpusStatus").value="draft";$("humanVerified").checked=false;$("seedSelect").value="";}
    tool("polygon");repaint();}
async function save(complete=$('completed').checked, forceDraft=false) {
    if(!state.current||!state.ready)return;
    if(state.saving)throw new Error("Sauvegarde déjà en cours.");
    if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant la sauvegarde.");
    state.saving=true;
    const controls=[...document.querySelectorAll("aside button,aside input,aside select")].map(e=>[e,e.disabled]);
    controls.forEach(([e])=>{e.disabled=true;});
    status("Sauvegarde du tracé en cours…");
    try {
        const extra=state.corpus?{category:$("category").value,extent:$("extent").value,
            status:forceDraft?"draft":complete||$("corpusStatus").value==="preannotated_ai"?$("corpusStatus").value:"draft",reviewer:$("reviewer").value,
            human_verified:$("humanVerified").checked,seed_id:state.seedId}:{};
        const result=await api("/api/save",{case_id:state.current.id,object_id:state.objectId,source_sha256:state.sourceHash,
            name:$("name").value,difficulty:$("difficulty").value,entries:state.entries,completed:complete,...extra});
        state.objectId=result.object_id;state.dirty=false;
        const saved=(state.corpus?"État : "+result.status:result.completed?"Objet terminé":"Brouillon sauvegardé")+". Révision "+result.revision+" enregistrée : "+result.truth+"\nCet enregistrement suffit pour transmettre le tracé à l’analyse. Les originaux restent intacts.";
        status(saved);
        try {await refreshRevisions();} catch(error){status(saved+"\nListe des objets non actualisée : "+error.message);}
    } finally {state.saving=false;controls.forEach(([e,disabled])=>{e.disabled=disabled;});}
}
async function choosePhoto(id) {
    const previous=state.current?.id;
    if(state.loading||state.saving){$("caseSelect").value=previous||"";return;}
    state.loading=true;
    try {
        if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant de changer de photo.");
        if(state.dirty)await save(false);
        state.ready=false;status("Ouverture de la photo…");
        const {response,data:image}=await localRequest("/api/image?id="+encodeURIComponent(id),{headers:{"X-IPR-Token":token}},"blob");
        state.current=state.cases.find(c=>c.id===id);state.sourceHash=response.headers.get("X-IPR-Source-Sha256");
        if(state.blob)URL.revokeObjectURL(state.blob);
        state.blob=URL.createObjectURL(image);
        $("photo").src=state.blob;await $("photo").decode();
        canvas.width=$("photo").naturalWidth;canvas.height=$("photo").naturalHeight;
        $("metadata").textContent=state.current.file+" · "+(state.current.camera||"Boîtier inconnu")+" · "+(state.current.session||"Séance inconnue")+" · "+state.current.split;
        state.ready=true;resetObject();await refreshRevisions();
        if(state.corpus){
            await refreshProposals();
            $("exhaustiveClasses").querySelectorAll('input').forEach(input=>{input.checked=false;});
            $("importSeed").disabled=state.current.split==="test";
            $("importSeed").textContent=state.current.split==="test"?"Test réservé : annotation manuelle uniquement":"Importer dans un nouvel objet";
        }
        fit();status("Photo prête. Nommez précisément l'objet puis tracez son contour.");
    } catch(error) {$("caseSelect").value=previous||"";status(error.message);}
    finally{state.loading=false;}
}
canvas.addEventListener("pointerdown",event=>{
    if(!state.ready||state.saving||state.loading||event.button!==0)return;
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
$("undo").onclick=()=>{
    if(state.polygon.length)state.polygon.pop();
    else {
        const removed=state.guideUndo.at(-1);
        if(removed&&removed.entries===state.entries&&removed.length===state.entries.length){
            state.entries.splice(removed.index,0,removed.entry);state.guideUndo.pop();
        } else state.entries.pop();
        dirty();
    }
    repaint();
};
$("fit").onclick=fit;$("actual").onclick=()=>zoom(1);$("zoomIn").onclick=()=>zoom(state.zoom*1.4);$("zoomOut").onclick=()=>zoom(state.zoom/1.4);
$("showMask").onchange=repaint;
$("radius").oninput=()=>{$("radiusValue").textContent=$("radius").value+" %";};
$("name").oninput=dirty;$("difficulty").onchange=dirty;
$("completed").onchange=()=>{state.dirty=true;};
$("save").onclick=()=>save().catch(e=>status(e.message));
$("saveDraft").onclick=async()=>{
    try {
        if(state.loading||state.saving)return;
        if(state.polygon.length){
            if(state.polygon.length<3)throw new Error("Ajoutez au moins trois points au contour avant de le fermer et de le sauvegarder.");
            finishPolygon();
        }
        await save(false,true);
        $("completed").checked=false;
        if(state.corpus){$("corpusStatus").value="draft";$("humanVerified").checked=false;}
    } catch(e){status(e.message);}
};
$("caseSelect").onchange=()=>choosePhoto($("caseSelect").value);
$("revisionSelect").onchange=async()=>{
    if(state.loading||state.saving)return;
    state.loading=true;
    const id=$("revisionSelect").value;
    try{if(state.polygon.length)throw new Error("Fermez ou annulez le contour avant de changer d'objet.");
        if(state.dirty)await save(false);
        const r=state.revisions.find(r=>r.object_id===id);
        if(!r){resetObject();return;}
        state.objectId=r.object_id;state.entries=r.entries;state.guideUndo=[];state.polygon=[];state.live=null;state.dirty=false;
        state.seedId=r.seed?.review_id||null;state.seedImage=null;
        if(state.corpus){
            $("category").value=r.category||"unclassified";$("extent").value=r.extent||"";
            $("corpusStatus").value=r.status||"draft";$("humanVerified").checked=!!r.human_verified;
            if(r.reviewer)$("reviewer").value=r.reviewer;
            if(state.seedId)await loadSeed(state.seedId);
        }
        $("name").value=r.name;$("difficulty").value=r.difficulty;$("completed").checked=r.completed;
        $("revisionSelect").value=id;repaint();status("Révision rechargée. Origine et état de relecture conservés.");
    }catch(e){$("revisionSelect").value=state.objectId||"";status(e.message);}finally{state.loading=false;}
};
async function exportSubset(split){try{if(state.dirty)await save();const r=await api("/api/export",{split});status("Manifeste exporté : "+r.path);}catch(e){status(e.message);}}
$("export").onclick=()=>exportSubset("development");
$("exportReserve").onclick=()=>exportSubset("reserve");
window.addEventListener("keydown",event=>{
    if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==="s"){event.preventDefault();$("save").click();return;}
    if(state.saving){event.preventDefault();return;}
    if(state.loading||["INPUT","SELECT","TEXTAREA"].includes(document.activeElement.tagName))return;
    if((event.ctrlKey||event.metaKey)&&event.key.toLowerCase()==="z"){event.preventDefault();$("undo").click();}
    else if(event.key==="Enter"&&state.polygon.length){event.preventDefault();finishPolygon();}
    else if(event.key==="Escape"){state.polygon=[];state.live=null;repaint();}
    else {const selected={f:"foreground",b:"background",u:"unknown",g:"polygon",p:"positive",n:"negative",v:"pan"}[event.key.toLowerCase()];if(selected)tool(selected);}
});
window.addEventListener("beforeunload",event=>{if(state.dirty||state.polygon.length){event.preventDefault();event.returnValue="";}});
async function loadSeed(id){
    const {data}=await localRequest("/api/seed?id="+encodeURIComponent(state.current.id)+"&seed="+encodeURIComponent(id),{headers:{"X-IPR-Token":token}},"blob");
    const url=URL.createObjectURL(data),image=new Image();
    try{image.src=url;await image.decode();state.seedImage=image;state.seedId=id;$("seedSelect").value=id;}finally{URL.revokeObjectURL(url);}
}
async function refreshProposals(){
    if(!state.current)return;
    const id=state.current.id;
    const proposals=await api("/api/proposals?id="+encodeURIComponent(id));
    if(state.current?.id!==id)return;
    $("seedSelect").replaceChildren(new Option("Masque manuel vide",""));
    for(const p of proposals)$("seedSelect").add(new Option((p.description||"Proposition modèle")+" · "+(p.old_label||p.id.slice(0,8)),p.id));
    $("seedSelect").value=state.seedId||"";
}
$("refreshProposals").onclick=()=>refreshProposals().catch(e=>status(e.message));
$("importSeed").onclick=async()=>{
    if(!state.current||!state.ready||state.loading||state.saving)return;
    const id=$("seedSelect").value;
    try{
        if(state.polygon.length)throw new Error("Fermez ou annulez le contour en cours.");
        if(state.dirty)await save(false);
        state.loading=true;resetObject();
        if(id)await loadSeed(id);
        dirty();repaint();status("Nouvel objet en brouillon. Définissez son intention, corrigez le contour au zoom puis relisez-le.");
    }catch(e){status(e.message);}finally{state.loading=false;}
};
for(const id of ["category","extent"])$(id).addEventListener("input",dirty);
for(const id of ["corpusStatus","reviewer","humanVerified"])$(id).addEventListener("change",()=>{
    if(state.objectId||state.entries.length||state.seedId||$("name").value||$("extent").value)state.dirty=true;
});
$("savePhotoReview").onclick=async()=>{try{
    if(!state.current)throw new Error("Choisissez une photo.");
    if(state.dirty)throw new Error("Sauvegardez l'objet avant de vérifier l'inventaire de la photo.");
    const selected=id=>[...$(id).querySelectorAll("input:checked")].map(e=>e.value);
    await api("/api/photo-review",{case_id:state.current.id,reviewer:$("reviewer").value,
        confirmed:$("photoConfirmed").checked,exhaustive_categories:selected("exhaustiveClasses"),main_subject_ids:selected("subjectChoices")});
    status("Inventaire de la photo enregistré. Toute révision ultérieure l'invalidera : refaites alors cette vérification.");
}catch(e){status(e.message);}};
$("corpusExport").onclick=async()=>{try{if(state.polygon.length)throw new Error("Contour encore ouvert : utilisez Fermer et sauvegarder en brouillon pour conserver votre tracé. L’export exige ensuite un objet relu.");if(state.dirty)await save();const r=await api("/api/corpus-export",{});status("Corpus relu exporté : "+r.path);}catch(e){status(e.message);}};
$("refreshCoverage").onclick=async()=>{try{
    const counts=(await api("/api/coverage")).counts,lines=[];
    for(const [split,label] of [["train","Apprentissage"],["validation","Validation"],["test","Test final réservé"]]){
        const c=counts[split];
        lines.push(label+" : "+c.photos_available+" fichiers proposés ("+(c.captures_available??c.photos_available)+" prises identifiées), "+c.photos_annotated+" annotés, "+c.groups+" groupes annotés, "+c.reviewed_masks+" masques relus, "+(c.ai_pending_masks||0)+" préannotations IA à relire.");
        for(const [category,photos] of Object.entries(c.category_photos))lines.push("  "+category+" : "+photos+" photo(s), "+c.categories[category]+" masque(s)");
    }
    $("coverage").textContent=lines.join("\n");
}catch(e){status(e.message);}};
api("/api/catalog").then(data=>{state.cases=data.cases;state.corpus=data.mode==="corpus";
    if(state.corpus){
        document.querySelector("header strong").textContent="IPR · Constitution du corpus B5";
        document.querySelector("header span").textContent="Local · références humaines séparées des essais modèle";
        for(const id of ["corpusIntent","corpusReview","corpusPhoto"])$(id).hidden=false;
        for(const id of ["export","exportReserve"])$(id).hidden=true;
        for(const [id,name] of Object.entries(data.categories)){
            $("category").add(new Option(name,id));
            if(["unclassified","other"].includes(id))continue;
            const label=document.createElement("label"),input=document.createElement("input");
            input.type="checkbox";input.value=id;label.className="check";
            label.append(input,document.createTextNode(name));$("exhaustiveClasses").append(label);
        }
    }
    $("caseSelect").add(new Option("Choisir une photo…",""));
    for(const c of data.cases)$("caseSelect").add(new Option(c.file+" · "+c.split+(c.alternative_render_of?" · version alternative":""),c.id));
    status("Prêt. Les annotations sont conservées dans "+data.output);tool("polygon");
}).catch(e=>status(e.message));
