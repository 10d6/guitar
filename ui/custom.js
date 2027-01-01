// The neck: which string and fret each note is on, as the guitar plays. High E on top, as in tablature.
export function register(sk) {
  const FRETS = 19, W = 1000, H = 150, LEFT = 54, TOP = 14, GAP = 22;
  const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"], OPEN = [64, 59, 55, 50, 45, 40];
  const wire = (i) => TOP + i * GAP;
  const fretX = (f) => LEFT + ((W - LEFT - 12) * f) / FRETS;
  const dotX = (f) => (f <= 0 ? LEFT - 18 : (fretX(f - 1) + fretX(f)) / 2);

  sk.widget("neck", (el, ctx) => {
    const svg = (tag, attrs, parent) => {
      const n = document.createElementNS("http://www.w3.org/2000/svg", tag);
      for (const k in attrs) n.setAttribute(k, attrs[k]);
      if (parent) parent.appendChild(n);
      return n;
    };
    const root = svg("svg", { viewBox: `0 0 ${W} ${H}`, role: "img", "aria-label": "The guitar's neck: the strings and frets being played", class: "neck" });
    for (let f = 0; f <= FRETS; ++f) svg("line", { x1: fretX(f), x2: fretX(f), y1: wire(0), y2: wire(5), class: f ? "neck-fret" : "neck-nut" }, root);
    for (const f of [3, 5, 7, 9, 12, 15, 17, 19]) svg("text", { x: dotX(f), y: H - 6, class: "neck-number" }, root).textContent = f;
    for (let i = 0; i < 6; ++i) {
      svg("line", { x1: LEFT, x2: W - 12, y1: wire(i), y2: wire(i), class: "neck-string", "stroke-width": 1 + i * 0.35 }, root);
      svg("text", { x: 10, y: wire(i) + 4, class: "neck-number neck-name" }, root).textContent = "EBGDAE"[i];
    }
    const hand = svg("rect", { y: wire(5) + 7, height: 4, rx: 2, class: "neck-hand" }, root);
    const showHand = (f) => { hand.setAttribute("x", fretX(f - 1) + 2); hand.setAttribute("width", fretX(Math.min(FRETS, f + 3)) - fretX(f - 1) - 4); };
    showHand(1);
    const layer = svg("g", {}, root), dots = new Map();
    const frame = document.createElement("div");      // on a phone the neck scrolls, not the page
    frame.className = "neck-frame";
    frame.appendChild(root);
    el.appendChild(frame);
    el.classList.add("neck-control");

    ctx.onMessage("neck", (place, string, fret, state) => {
      let d = dots.get(place);
      if (!state) { if (d) { d.remove(); dots.delete(place); } return; }
      if (!d) {
        d = svg("g", {}, layer);
        svg("circle", { r: 10 }, d);
        svg("text", {}, d);
        dots.set(place, d);
      }
      const at = Math.min(fret, FRETS);      // a keyboard goes higher than the neck is drawn
      d.setAttribute("class", state === 2 ? "neck-dot neck-down" : "neck-dot");
      d.setAttribute("transform", `translate(${dotX(at)} ${wire(string)})`);
      d.lastChild.textContent = NAMES[(((OPEN[string] + fret) % 12) + 12) % 12];
    });
    ctx.onMessage("neck.hand", showHand);
    ctx.send("neck.ask");
  });
}
