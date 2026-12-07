"use strict";
const $ = id => document.getElementById(id);
const token = new URLSearchParams(location.hash.slice(1)).get("token") || "";
const state = {
    cases: [],
    current: null,
    session: null,
    result: null,
    selected: 0,
    points: [],
    labels: [],
    mode: "positive",
    epoch: 0,
    request: 0,
    compare: 0,
    zoom: 1,
    ready: false,
    blobs: [],
    predictionUrls: [],
    referenceUrl: null,
    pending: false,
    box: null,
    dragBox: null
};
const canvas = $("clicks"),
    ctx = canvas.getContext("2d");

function status(text) {
    $("status").textContent = text;
}
async function api(path, body) {
    const options = {
        headers: {
            "X-IPR-Token": token
        }
    };
    if (body !== undefined) {
        options.method = "POST";
        options.headers["Content-Type"] = "application/json";
        options.body = JSON.stringify(body);
    }
    const r = await fetch(path, options);
    const d = await r.json();
    if (!r.ok) throw new Error(d.error || "Erreur locale");
    return d;
}

function imageUrl(base64) {
    const bytes = Uint8Array.from(atob(base64), c => c.charCodeAt(0));
    const url = URL.createObjectURL(new Blob([bytes], {
        type: "image/png"
    }));
    state.blobs.push(url);
    return url;
}

function forget(urls) {
    for (const url of urls) URL.revokeObjectURL(url);
    state.blobs = state.blobs.filter(url => !urls.includes(url));
}

function clearReference() {
    $("truth").removeAttribute("src");
    if (state.referenceUrl) forget([state.referenceUrl]);
    state.referenceUrl = null;
}

function clearCandidates() {
    forget(state.predictionUrls);
    state.predictionUrls = [];
    $("candidates").replaceChildren();
}

function releaseImages() {
    forget(state.blobs.slice());
    state.predictionUrls = [];
    state.referenceUrl = null;
}

function mode(value) {
    state.mode = value;
    $("positive").classList.toggle("active", value === "positive");
    $("negative").classList.toggle("active", value === "negative");
    $("pan").classList.toggle("active", value === "pan");
    $("boxTool").classList.toggle("active", value === "box");
    canvas.style.cursor = value === "pan" ? "grab" : "crosshair";
}

function zoom(value) {
    if (!state.ready) return;
    state.zoom = Math.max(.05, Math.min(4, value));
    $("surface").style.width = canvas.width * state.zoom + "px";
    $("surface").style.height = canvas.height * state.zoom + "px";
    $("zoomText").textContent = Math.round(state.zoom * 100) + " %";
    drawClicks();
}

function fit() {
    zoom(Math.min($("viewport").clientWidth / canvas.width, $("viewport").clientHeight / canvas.height));
}

function controls() {
    const valid = !!state.result && !state.pending && !state.dragBox;
    $("save").disabled = !valid;
    $("reference").disabled = !valid || !state.current?.reference_available;
    $("undo").disabled = !state.points.length;
    $("reset").disabled = !state.ready;
}

function drawClicks() {
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    const scale = 1 / state.zoom;
    ctx.lineWidth = 2 * scale;
    for (let i = 0; i < state.points.length; i++) {
        const [u, v] = state.points[i], x = u * canvas.width, y = v * canvas.height;
        ctx.strokeStyle = state.labels[i] ? "#fff" : "#ff6177";
        ctx.beginPath();
        ctx.arc(x, y, 7 * scale, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(x - 4 * scale, y);
        ctx.lineTo(x + 4 * scale, y);
        if (state.labels[i]) {
            ctx.moveTo(x, y - 4 * scale);
            ctx.lineTo(x, y + 4 * scale);
        }
        ctx.stroke();
    }
    $("clickCount").textContent = state.points.length + " clic(s) · " + state.labels.filter(v => v === 1).length + " positif(s)";
    if(state.box){
        ctx.strokeStyle="#ffce61";
        ctx.strokeRect(state.box[0]*canvas.width,state.box[1]*canvas.height,
            (state.box[2]-state.box[0])*canvas.width,(state.box[3]-state.box[1])*canvas.height);
    }
}

function invalidate() {
    state.result = null;
    state.compare++;
    document.querySelectorAll(".candidate").forEach(b => {
        b.disabled = true;
    });
    clearReference();
    $("comparison").textContent = "La référence reste cachée jusqu'à une nouvelle comparaison.";
    controls();
}
async function load(id) {
    const epoch = ++state.epoch;
    state.request = 0;
    state.ready = false;
    state.points = [];
    state.labels = [];
    state.box = null;state.dragBox = null;
    state.pending = true;
    $("reference").checked = false;
    invalidate();
    clearCandidates();
    $("mask").removeAttribute("src");
    drawClicks();
    status("Analyse initiale de la photo… Le premier chargement du modèle peut prendre quelques secondes.");
    try {
        const d = await api("/api/prepare", {
            id
        });
        if (epoch !== state.epoch) return;
        releaseImages();
        state.current = state.cases.find(c => c.id === id);
        state.session = d.session;
        $("photo").src = imageUrl(d.image);
        await $("photo").decode();
        if (epoch !== state.epoch) return;
        canvas.width = d.size[0];
        canvas.height = d.size[1];
        state.ready = true;
        state.pending = false;
        $("target").textContent = "Objet voulu : " + state.current.target + " · " + state.current.camera;
        $("timing").textContent = d.engine + " · Analyse " + d.size.join(" × ") + " px · Encodage " + Math.round(d.encode_ms) + " ms" + (d.cache_reused ? " (cache réutilisé)" : "") + " · Source " + d.source_size.join(" × ") + " px";
        mode("positive");
        fit();
        controls();
        status("Photo prête. Cliquez dans l'objet, puis choisissez une proposition.");
    } catch (e) {
        if (epoch === state.epoch) {
            state.pending = false;
            controls();
            status(e.message);
        }
    }
}
async function predict(refine = true) {
    const epoch = state.epoch,
        request = ++state.request;
    const prior=refine && $("refineMask").checked && !state.pending ? state.result : null;
    const previousIndex=state.selected;
    invalidate();
    if (!state.labels.includes(1)) {
        state.pending = false;
        $("mask").removeAttribute("src");
        clearCandidates();
        controls();
        status("Ajoutez au moins un clic positif dans l'objet.");
        api("/api/clear", {
            session: state.session,
            revision: request
        }).catch(e => {
            if (epoch === state.epoch && request === state.request) status(e.message);
        });
        return;
    }
    state.pending = true;
    controls();
    status("Calcul des propositions… L'analyse de l'image est conservée.");
    try {
        const d = await api("/api/predict", {
            session: state.session,
            revision: request,
            points: state.points.map(p => p.slice()),
            labels: state.labels.slice(),
            box: state.box ? state.box.slice() : null,
            previous_result_id: prior ? prior.result_id : null,
            previous_index: prior ? previousIndex : null
        });
        if (epoch !== state.epoch || request !== state.request) return;
        state.pending = false;
        state.result = d;
        state.selected = d.suggested_index;
        clearCandidates();
        for (const c of d.candidates) {
            c.url = imageUrl(c.overlay);
            state.predictionUrls.push(c.url);
            const button = document.createElement("button");
            button.className = "candidate";
            button.dataset.index = c.index;
            const text = document.createElement("strong");
            text.textContent = "Proposition " + (c.index + 1);
            const score = document.createElement("small");
            score.textContent = "Score interne : " + c.score.toFixed(3) + " (pas une fiabilité)";
            const preview = document.createElement("div");
            preview.className = "preview";
            for (const url of [$("photo").src, c.url]) {
                const image = document.createElement("img");
                image.src = url;
                image.alt = "";
                preview.append(image);
            }
            button.append(text, score, preview);
            button.onclick = () => choose(c.index);
            $("candidates").append(button);
        }
        choose(state.selected);
        controls();
        status("Propositions prêtes en " + Math.round(d.predict_ms) + " ms. Choisissez un masque ou ajoutez un clic pour préciser l'objet.");
    } catch (e) {
        if (epoch === state.epoch && request === state.request) {
            state.pending = false;
            controls();
            status(e.message);
        }
    }
}

function choose(index) {
    if (!state.result || state.pending) return;
    state.selected = index;
    $("mask").src = state.result.candidates[index].url;
    document.querySelectorAll(".candidate").forEach(b => b.classList.toggle("active", Number(b.dataset.index) === index));
    compare();
}
async function compare() {
    const number = ++state.compare;
    clearReference();
    if (!$("reference").checked || !state.result) {
        $("comparison").textContent = "La référence manuelle reste cachée.";
        return;
    }
    const epoch = state.epoch,
        id = state.result.result_id,
        index = state.selected;
    try {
        const d = await api("/api/compare", {
            session: state.session,
            result_id: id,
            index
        });
        if (number !== state.compare || epoch !== state.epoch || !$("reference").checked) return;
        state.referenceUrl = imageUrl(d.overlay);
        $("truth").src = state.referenceUrl;
        $("comparison").textContent = "IoU : " + (d.metrics.iou === null ? "non défini" : d.metrics.iou.toFixed(3)) + " · F de frontière : " + (d.metrics.boundary_f === null ? "non défini" : d.metrics.boundary_f.toFixed(3)) + " · comparaison de développement";
    } catch (e) {
        if (number === state.compare) $("comparison").textContent = e.message;
    }
}
canvas.onpointerdown = event => {
    if (!state.ready || event.button !== 0) return;
    canvas.setPointerCapture(event.pointerId);
    if (state.mode === "pan") {
        state.pan = {
            x: event.clientX,
            y: event.clientY,
            left: $("viewport").scrollLeft,
            top: $("viewport").scrollTop
        };
        return;
    }
    if(state.mode==="box"){
        state.dragBox=normalizedPoint(event);
        state.box=null;
        invalidate();
        return;
    }
    if (state.points.length >= 32) {
        status("Limite de 32 clics atteinte. Annulez un clic ou recommencez.");
        return;
    }
    const r = canvas.getBoundingClientRect();
    state.points.push([Math.max(0, Math.min(.999999, (event.clientX - r.left) / r.width)), Math.max(0, Math.min(.999999, (event.clientY - r.top) / r.height))]);
    state.labels.push(event.shiftKey || state.mode === "negative" ? 0 : 1);
    drawClicks();
    predict();
};
canvas.onpointermove = e => {
    if (state.pan) {
        $("viewport").scrollLeft = state.pan.left + state.pan.x - e.clientX;
        $("viewport").scrollTop = state.pan.top + state.pan.y - e.clientY;
    }
    if(state.dragBox){
        const end=normalizedPoint(e),start=state.dragBox;
        state.box=[Math.min(start[0],end[0]),Math.min(start[1],end[1]),Math.max(start[0],end[0]),Math.max(start[1],end[1])];
        drawClicks();
    }
};
function normalizedPoint(event){
    const r=canvas.getBoundingClientRect();
    return [Math.max(0,Math.min(.999999,(event.clientX-r.left)/r.width)),Math.max(0,Math.min(.999999,(event.clientY-r.top)/r.height))];
}
canvas.onpointerup = () => {
    state.pan = null;
    if(state.dragBox){
        const box=state.box;state.dragBox=null;
        if(!box||box[2]-box[0]<.005||box[3]-box[1]<.005){state.box=null;status("Tracez un cadre plus grand.");drawClicks();return;}
        mode("positive");predict(false);
    }
};
canvas.onpointercancel=()=>{state.pan=null;if(state.dragBox){state.dragBox=null;state.box=null;drawClicks();predict(false);}};
$("positive").onclick = () => mode("positive");
$("negative").onclick = () => mode("negative");
$("pan").onclick = () => mode("pan");
$("boxTool").onclick=()=>mode("box");
$("clearBox").onclick=()=>{if(!state.ready)return;state.box=null;state.dragBox=null;drawClicks();predict(false);};
$("undo").onclick = () => {
    if (!state.ready) return;
    state.points.pop();
    state.labels.pop();
    drawClicks();
    predict(false);
};
$("reset").onclick = () => {
    if (!state.ready) return;
    state.points = [];
    state.labels = [];
    state.box = null;state.dragBox = null;
    drawClicks();
    predict(false);
};
$("caseSelect").onchange = () => {
    if ($("caseSelect").value) load($("caseSelect").value);
};
$("fit").onclick = fit;
$("actual").onclick = () => zoom(1);
$("plus").onclick = () => zoom(state.zoom * 1.4);
$("minus").onclick = () => zoom(state.zoom / 1.4);
$("reference").onchange = compare;
$("save").onclick = async () => {
    if (!state.result || state.pending) return;
    const epoch = state.epoch,
        id = state.result.result_id;
    try {
        const d = await api("/api/save", {
            session: state.session,
            result_id: id,
            index: state.selected
        });
        if (epoch === state.epoch && state.result?.result_id === id) status("Essai enregistré : " + d.path + ". Références manuelles inchangées.");
    } catch (e) {
        if (epoch === state.epoch) status(e.message);
    }
};
window.addEventListener("keydown", e => {
    if (["INPUT", "SELECT", "TEXTAREA"].includes(document.activeElement.tagName)) return;
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "z") {
        e.preventDefault();
        $("undo").click();
    } else {
        const value = {
            p: "positive",
            n: "negative",
            c: "box",
            v: "pan"
        } [e.key.toLowerCase()];
        if (value) mode(value);
    }
});
api("/api/catalog").then(d => {
    state.cases = d.cases;
    for (const c of d.cases) $("caseSelect").add(new Option(c.target + " · " + c.file, c.id));
    controls();
    status("Prêt. Choisissez une photo de développement. Aucun modèle n'est chargé avant ce choix.");
}).catch(e => status(e.message));
