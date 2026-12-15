"use strict";

const $ = id => document.getElementById(id);
const editor = $("source"), panel = $("inspection");
const STAGES = [
  ["lex", "Lexical analysis", "tokens"], ["parse", "Syntax analysis", "ast"],
  ["semantic", "Semantic analysis", "symbols"], ["ir", "Independent IR", "ir"],
  ["llvm", "LLVM IR lowering", "llvm"], ["assembly", "Native assembly", "assembly"],
  ["link", "Assembly & linking", null], ["execute", "Execution", null],
];
const TABS = [
  ["tokens", "Tokens"], ["ast", "AST"], ["symbols", "Symbols"], ["ir", "Student IR"],
  ["cfg", "Control Flow"], ["llvm", "LLVM IR"], ["assembly", "Assembly"], ["diagnostics", "Diagnostics"],
];
const LABEL = {"not-started": "Not started", running: "Running", passed: "Passed",
  failed: "Failed", "not-applicable": "N/A"};
const stages = new Map();
let examples = [], selected, busy = false, tab = "tokens", diagnostics = [];
let selectedFunction = "", selectedBlock = "";

function node(tag, text, className) {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
}

function button(text, action, className) {
  const element = node("button", text, className);
  element.type = "button";
  element.onclick = action;
  return element;
}

function spanLocation(span) {
  return span ? span.start.line + ":" + span.start.column : "";
}

function editorOffset(pos) {
  const lines = editor.value.split("\n");
  const prefix = lines.slice(0, pos.line - 1).reduce((sum, line) => sum + line.length + 1, 0);
  return prefix + Array.from(lines[pos.line - 1] || "").slice(0, pos.column - 1).join("").length;
}

function reveal(span) {
  if (!span) return;
  const start = editorOffset(span.start);
  editor.focus({preventScroll: true});
  editor.setSelectionRange(start, span.end ? editorOffset(span.end) : start);
  const lineHeight = parseFloat(getComputedStyle(editor).lineHeight);
  editor.scrollTop = Math.max(0, (span.start.line - 3) * lineHeight);
  syncScroll();
  cursor();
}

function syncScroll() {
  $("highlight").scrollTop = editor.scrollTop;
  $("highlight").scrollLeft = editor.scrollLeft;
  $("gutter").scrollTop = editor.scrollTop;
}

function cursor() {
  const prefix = editor.value.slice(0, editor.selectionStart).split("\n");
  $("cursor").textContent = "Ln " + prefix.length + ", Col " + (Array.from(prefix.at(-1)).length + 1);
}

function highlight() {
  const pattern = /\/\/[^\n]*|\/\*[\s\S]*?(?:\*\/|$)|\b(?:int|void|if|else|while|for|break|continue|return)\b|\b[0-9]+\b/g;
  const source = editor.value;
  const bad = new Set(diagnostics.filter(d => d.span).map(d => d.span.start.line));
  const code = document.createDocumentFragment(), numbers = document.createDocumentFragment();
  let line, lineNumber = 0, offset = 0;
  function addLine() {
    lineNumber++;
    const marked = bad.has(lineNumber) ? " marked" : "";
    line = node("span", undefined, "code-line" + marked);
    code.append(line);
    numbers.append(node("div", lineNumber, marked));
  }
  function write(text, type) {
    text.split("\n").forEach((part, index) => {
      if (index) addLine();
      if (part) line.append(type ? node("span", part, type) : document.createTextNode(part));
    });
  }
  addLine();
  for (const match of source.matchAll(pattern)) {
    write(source.slice(offset, match.index));
    write(match[0], match[0].startsWith("/") ? "hl-comment" : /^\d/.test(match[0]) ? "hl-number" : "hl-keyword");
    offset = match.index + match[0].length;
  }
  write(source.slice(offset));
  $("highlight").replaceChildren(code);
  $("gutter").replaceChildren(numbers);
  syncScroll();
}

function stageView() {
  const list = $("pipeline");
  if (!list.children.length) STAGES.forEach(([id, label, target], i) => {
    const item = node("li");
    const control = button(undefined, () => {
      if (stages.get(id)?.status === "failed" && diagnostics.length) selectTab("diagnostics");
      else if (target) selectTab(target);
      else $("console-log").focus();
    });
    control.append(node("span", String(i + 1).padStart(2, "0"), "stage-number"),
      node("span", label), node("small"));
    item.append(control);
    list.append(item);
  });
  STAGES.forEach(([id], i) => {
    const status = stages.get(id)?.status || "not-started";
    const control = list.children[i].firstChild;
    control.dataset.status = status;
    control.lastChild.textContent = LABEL[status];
    control.lastChild.title = status === "not-applicable" ? "Not applicable" : LABEL[status];
  });
}

function resetArtifacts() {
  stages.clear();
  diagnostics = [];
  selectedFunction = "";
  selectedBlock = "";
  stageView();
  $("console-log").textContent = "";
  $("outcome").textContent = "";
}

function actionState() {
  $("check").disabled = busy || !selected;
  $("compile").disabled = busy || !selected;
  $("run").disabled = busy || !selected?.runnable || editor.value !== selected.source;
  $("reset").disabled = busy || !selected;
  editor.disabled = busy || !selected;
  $("examples").querySelectorAll("button").forEach(control => control.disabled = busy);
}

function loadExample(example) {
  selected = example;
  editor.value = example.source;
  editor.setSelectionRange(0, 0);
  editor.scrollTop = 0;
  editor.scrollLeft = 0;
  $("editor-file").textContent = example.filename;
  $("toolbar-file").textContent = example.filename;
  $("state").textContent = "Ready";
  $("examples").querySelectorAll("button").forEach((control, i) =>
    control.setAttribute("aria-current", examples[i] === selected ? "true" : "false"));
  resetArtifacts();
  actionState();
  highlight();
  cursor();
  paint();
}

function log(line) {
  const console = $("console-log");
  console.append(document.createTextNode((console.textContent ? "\n" : "") + line));
  console.scrollTop = console.scrollHeight;
}

function applyEvent(event) {
  if (event.stage) {
    stages.set(event.stage, event);
    stageView();
    if (event.status === "running") {
      $("state").textContent = STAGES.find(stage => stage[0] === event.stage)[1] + "…";
    } else if (event.status === "passed" && event.stage === "assembly") {
      log("LLVM backend and assembly validation passed.");
    } else if (event.status === "passed" && event.stage === "link") {
      log("Artifacts: " + Object.entries(event.data.artifacts).map(([name, size]) =>
        name + " (" + size + " bytes)").join(" · "));
    }
    if (event.diagnostics) {
      diagnostics = event.diagnostics;
      for (const d of diagnostics) log((d.span ? d.span.path + ":" + spanLocation(d.span) + ": " : "") + d.code + ": " + d.message);
      highlight();
      selectTab("diagnostics");
    } else {
      const stageTabs = {lex: "tokens", parse: "ast", semantic: "symbols", ir: "ir", llvm: "llvm", assembly: "assembly"};
      if ((event.status === "passed" || event.status === "failed") &&
          (stageTabs[event.stage] === tab || (tab === "cfg" && event.stage === "ir"))) paint();
    }
  }
  if (event.command) log("$ " + event.command.map(arg => /\s/.test(arg) ? JSON.stringify(arg) : arg).join(" "));
  if ("exit" in event) {
    if (event.stdout) log("stdout\n" + event.stdout.trimEnd());
    if (event.stderr) log("stderr\n" + event.stderr.trimEnd());
    log("Exit status: " + event.exit);
  }
}

async function run(action) {
  busy = true;
  resetArtifacts();
  actionState();
  paint();
  $("state").textContent = "Starting";
  log(action === "check" ? "Checking source through semantic analysis." : "Compiling through the C Minor pipeline.");
  try {
    const response = await fetch("/api/compile", {
      method: "POST", headers: {"Content-Type": "application/json"},
      body: JSON.stringify({action, example: selected.id, source: editor.value}),
    });
    if (!response.ok) throw new Error((await response.json()).error);
    const reader = response.body.getReader();
    const decoder = new TextDecoder();
    let buffer = "", done = false;
    for (;;) {
      const chunk = await reader.read();
      if (chunk.done) break;
      buffer += decoder.decode(chunk.value, {stream: true});
      const lines = buffer.split("\n");
      buffer = lines.pop();
      for (const line of lines) {
        const event = JSON.parse(line);
        if (event.done) done = true;
        else applyEvent(event);
      }
    }
    if (!done) throw new Error("The compiler stream ended early.");
    const result = stages.get("execute")?.data;
    if (result) {
      $("state").textContent = result.exit === 0 ? "Execution complete" : "Program exited nonzero";
      $("outcome").textContent = "Compilation passed · Program exit " + result.exit;
      if (!result.stdout && !result.stderr) log("The program produced no stdout or stderr.");
    } else if ([...stages.values()].some(stage => stage.status === "failed")) {
      $("state").textContent = "Pipeline failed";
      $("outcome").textContent = "See failed stage";
    } else {
      $("state").textContent = action === "check" ? "Check passed" : "Compilation passed";
      $("outcome").textContent = action === "check" ? "Semantic validation passed" : "Assembly generated · Execution not requested";
    }
  } catch (error) {
    diagnostics = [{code: "STUDIO_REQUEST", severity: "error", message: error.message}];
    for (const stage of stages.values()) if (stage.status === "running") stage.status = "failed";
    stageView();
    $("state").textContent = "Request failed";
    log(error.message);
    selectTab("diagnostics");
  } finally {
    busy = false;
    actionState();
  }
}

function selectTab(name, focus = false) {
  tab = name;
  paint();
  if (focus) $("tab-" + name).focus();
}

function buildTabs() {
  TABS.forEach(([id, label], index) => {
    const control = button(label, () => selectTab(id));
    control.id = "tab-" + id;
    control.setAttribute("role", "tab");
    control.setAttribute("aria-controls", "inspection");
    control.onkeydown = event => {
      const keys = {ArrowLeft: (index + TABS.length - 1) % TABS.length,
        ArrowRight: (index + 1) % TABS.length, Home: 0, End: TABS.length - 1};
      if (event.key in keys) {
        event.preventDefault();
        selectTab(TABS[keys[event.key]][0], true);
      }
    };
    $("tabs").append(control);
  });
}

function empty(message) { panel.append(node("p", message, "empty")); }

function table(headings) {
  const grid = node("table"), head = grid.createTHead().insertRow();
  headings.forEach(title => {
    const th = node("th", title);
    th.scope = "col";
    head.append(th);
  });
  return [grid, grid.createTBody()];
}

function cell(row, value) {
  const td = row.insertCell();
  if (value instanceof HTMLElement) td.append(value);
  else td.textContent = value;
}

function labeledInput(parent, label, type) {
  const input = node("input");
  input.type = type;
  const wrapper = node("label", label);
  wrapper.append(input);
  parent.append(wrapper);
  return input;
}

function tokensView(tokens) {
  const bar = node("div", undefined, "controls");
  const search = labeledInput(bar, "Filter tokens", "search");
  const previous = button("Previous", () => { page--; show(); });
  const next = button("Next", () => { page++; show(); });
  const count = node("span", "", "muted");
  bar.append(previous, next, count);
  const [grid, rows] = table(["#", "Category", "Lexeme", "Start", "End"]);
  panel.append(bar, grid);
  let page = 0;
  function show() {
    const query = search.value.toLowerCase();
    const filtered = tokens.map((token, index) => [token, index])
      .filter(([token]) => (token.kind + " " + token.text).toLowerCase().includes(query));
    rows.replaceChildren();
    filtered.slice(page * 150, (page + 1) * 150).forEach(([token, index]) => {
      const row = rows.insertRow();
      cell(row, index + 1);
      cell(row, token.kind);
      cell(row, button(token.text || "(EOF)", () => reveal(token.span), "link-button mono"));
      cell(row, spanLocation(token.span));
      cell(row, token.span.end.line + ":" + token.span.end.column);
    });
    previous.disabled = page === 0;
    next.disabled = (page + 1) * 150 >= filtered.length;
    count.textContent = filtered.length ? (page * 150 + 1) + "–" + Math.min((page + 1) * 150, filtered.length)
      + " of " + filtered.length : "No matching tokens";
  }
  search.oninput = () => { page = 0; show(); };
  show();
}

function astView(nodes) {
  const top = node("ul", undefined, "tree");
  function branch(index, depth) {
    const data = nodes[index], item = node("li");
    const label = [data.role, data.kind, ...Object.values(data.attributes).filter(value => value !== null)].filter(value => value !== "").join(" ");
    if (data.children.length) {
      let children;
      const toggle = button("+", () => expand(children?.hidden ?? true), "tree-toggle");
      toggle.setAttribute("aria-label", "Toggle " + label);
      toggle.setAttribute("aria-expanded", "false");
      function expand(open) {
        if (!children && open) {
          children = node("ul", undefined, "tree");
          data.children.forEach(child => children.append(branch(child, depth + 1)));
          item.append(children);
        }
        if (children) children.hidden = !open;
        toggle.setAttribute("aria-expanded", String(open));
        toggle.textContent = open ? "−" : "+";
      }
      item.append(toggle, button(label, () => reveal(data.span), "link-button"),
        node("span", spanLocation(data.span), "tree-location"));
      if (depth === 0) expand(true);
    } else {
      item.append(button(label, () => reveal(data.span), "link-button tree-leaf"),
        node("span", spanLocation(data.span), "tree-location"));
    }
    return item;
  }
  top.append(branch(0, 0));
  panel.append(top);
}

function symbolsView(data) {
  const references = node("section", undefined, "reference-list");
  references.append(node("p", "Select a symbol to see its declaration and references.", "muted"));
  function inspect(symbol) {
    references.replaceChildren(node("h3", "#" + symbol.id + " " + symbol.name));
    (symbol.declarations.length ? symbol.declarations : [symbol.span]).forEach(span =>
      references.append(button("Declaration " + spanLocation(span), () => reveal(span))));
    symbol.references.forEach(ref =>
      references.append(button(ref.role + " " + spanLocation(ref.span) + " · S" + ref.scope, () => reveal(ref.span))));
    if (!symbol.references.length) references.append(node("p", "No resolved uses.", "muted"));
    references.scrollIntoView({block: "nearest"});
    reveal(symbol.span);
  }
  const parents = new Map(), symbols = new Map();
  for (const scope of data.scopes) {
    if (!parents.has(scope.parent)) parents.set(scope.parent, []);
    parents.get(scope.parent).push(scope);
  }
  for (const symbol of data.symbols) {
    if (!symbols.has(symbol.scope)) symbols.set(symbol.scope, []);
    symbols.get(symbol.scope).push(symbol);
  }
  function scopeView(scope) {
    const details = node("details", undefined, "scope");
    details.open = true;
    details.append(node("summary", "S" + scope.id + " · " + scope.kind + " · " + spanLocation(scope.span)));
    const entries = symbols.get(scope.id);
    if (entries) {
      const [grid, rows] = table(["ID / name", "Kind", "Type / signature", "Declared"]);
      entries.forEach(symbol => {
        const row = rows.insertRow();
        cell(row, button("#" + symbol.id + " " + symbol.name, () => inspect(symbol), "link-button mono"));
        cell(row, symbol.kind);
        cell(row, symbol.signature || symbol.type);
        cell(row, spanLocation(symbol.span));
      });
      details.append(grid);
    }
    (parents.get(scope.id) || []).forEach(child => details.append(scopeView(child)));
    return details;
  }
  (parents.get(null) || []).forEach(scope => panel.append(scopeView(scope)));
  panel.append(references);
}

function copy(text, control) {
  navigator.clipboard.writeText(text).then(() => {
    const label = control.textContent;
    control.textContent = "Copied";
    setTimeout(() => { control.textContent = label; }, 1000);
  }).catch(() => log("Clipboard access was denied; select the text to copy."));
}

function codeView(text, options = {}) {
  const bar = node("div", undefined, "controls");
  const pre = node("pre", undefined, "code-view");
  pre.tabIndex = 0;
  pre.setAttribute("aria-label", options.title || "Compiler output");
  const copyControl = button("Copy", () => copy(options.copyText || text, copyControl));
  bar.append(copyControl);
  if (options.file) bar.append(button("Download", () => {
    const url = URL.createObjectURL(new Blob([text], {type: "text/plain;charset=utf-8"}));
    const link = node("a");
    link.href = url;
    link.download = options.file;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }));
  const search = options.search ? labeledInput(bar, "Find", "search") : null;
  let lineToShow;
  text.trimEnd().split("\n").forEach((line, i) => {
    const row = node("span", undefined, "numbered-line");
    const number = node("span", i + 1, "num");
    number.setAttribute("aria-hidden", "true");
    row.append(number, document.createTextNode(line || " "));
    if (options.marker && line.trim() === options.marker + ":") {
      row.classList.add("marked");
      lineToShow = row;
    }
    pre.append(row);
  });
  if (search) search.oninput = () => {
    const query = search.value.toLowerCase();
    let first = null;
    Array.from(pre.children).forEach(row => {
      const hit = Boolean(query) && row.textContent.toLowerCase().includes(query);
      row.classList.toggle("marked", hit);
      if (hit && !first) first = row;
    });
    first?.scrollIntoView({block: "nearest"});
  };
  panel.append(bar, pre);
  lineToShow?.scrollIntoView({block: "nearest"});
}

function chooser(bar, title, items, value, change) {
  const label = node("label", title), select = node("select");
  for (const [key, caption] of items) {
    const option = node("option", caption);
    option.value = key;
    select.append(option);
  }
  select.value = value;
  select.onchange = () => change(select.value);
  label.append(select);
  bar.append(label);
  return select;
}

function irNav(data, withBlock) {
  const fn = data.functions.find(f => f.name === selectedFunction) || data.functions[0];
  if (!fn) return null;
  selectedFunction = fn.name;
  const bar = node("div", undefined, "controls");
  chooser(bar, "Function", data.functions.map(f => [f.name, f.name]), fn.name, value => {
    selectedFunction = value;
    selectedBlock = "";
    paint();
    panel.querySelector("select").focus();
  });
  if (withBlock) chooser(bar, "Basic block", [["", "All blocks"], ...fn.blocks.map(b => [b.label, b.label])],
    selectedBlock, value => {
      selectedBlock = value;
      paint();
      panel.querySelectorAll("select")[1].focus({preventScroll: true});
    });
  panel.append(bar);
  return fn;
}

function irInspector(data) {
  panel.append(node("p", "Independent three-address IR captures evaluation order and control flow before LLVM lowering.", "empty"));
  const fn = irNav(data, true);
  if (!fn) return;
  const start = data.text.indexOf("function #" + fn.id + " ");
  const end = data.text.indexOf("\nend\n", start);
  codeView(data.text.slice(start, end + 5), {marker: selectedBlock, copyText: data.text, title: "Student IR"});
}

function graphLayout(fn) {
  const outgoing = new Map(fn.blocks.map(block => [block.label, []]));
  fn.edges.forEach(edge => outgoing.get(edge.from).push(edge));
  const levels = new Map([[fn.entry, 0]]), rows = [], todo = [fn.entry];
  const back = new Set(), discovered = new Set(), active = new Set();
  function visit(block) {
    discovered.add(block);
    active.add(block);
    for (const edge of outgoing.get(block)) {
      if (active.has(edge.to)) back.add(edge);
      else if (!discovered.has(edge.to)) visit(edge.to);
    }
    active.delete(block);
  }
  visit(fn.entry);
  for (const label of todo) {
    const level = levels.get(label);
    (rows[level] ||= []).push(label);
    for (const edge of outgoing.get(label)) {
      if (!levels.has(edge.to)) {
        levels.set(edge.to, level + 1);
        todo.push(edge.to);
      }
    }
  }
  const columns = Math.max(...rows.map(row => row.length)), coords = new Map();
  rows.forEach((row, y) => row.forEach((label, x) => {
    coords.set(label, [55 + (x + (columns - row.length) / 2) * 190, 25 + y * 108]);
  }));
  return {coords, back, width: columns * 190 + 75, height: rows.length * 108};
}

function graphView(data) {
  const fn = irNav(data, false);
  if (!fn) return;
  const detail = node("section", undefined, "graph-detail");
  function selectBlock(label) {
    selectedBlock = label;
    panel.querySelectorAll(".graph-node").forEach(control =>
      control.setAttribute("aria-pressed", String(control.textContent === label)));
    const block = fn.blocks.find(candidate => candidate.label === label);
    const edges = fn.edges.filter(edge => edge.from === label);
    detail.replaceChildren(node("h3", label), node("pre", block.lines.join("\n"), "code-view"),
      button("Open block in Student IR", () => selectTab("ir", true)));
    if (edges.length) {
      const list = node("ul");
      edges.forEach(edge => {
        const item = node("li");
        item.append(button(edge.label + " → " + edge.to, () => selectBlock(edge.to)));
        list.append(item);
      });
      detail.append(list);
    }
  }
  if (fn.blocks.length <= 80) {
    const layout = graphLayout(fn), scroll = node("div", undefined, "graph-scroll");
    scroll.tabIndex = 0;
    scroll.setAttribute("aria-label", "Scrollable basic block graph");
    const graph = node("div", undefined, "graph"), canvas = node("canvas");
    graph.style.width = layout.width + "px";
    graph.style.height = layout.height + "px";
    canvas.width = layout.width;
    canvas.height = layout.height;
    canvas.setAttribute("aria-hidden", "true");
    graph.append(canvas);
    const ctx = canvas.getContext("2d");
    ctx.font = "11px monospace";
    ctx.strokeStyle = "#b8b1c5";
    ctx.fillStyle = "#DBD8E3";
    fn.edges.forEach(edge => {
      const [x, y] = layout.coords.get(edge.from), [u, v] = layout.coords.get(edge.to);
      const backward = v <= y, route = x - 21 - (y % 3) * 8;
      const start = x + (edge.label === "False" ? 94 : 49), finish = u + 71;
      ctx.setLineDash(layout.back.has(edge) ? [5, 4] : []);
      ctx.beginPath();
      if (backward) {
        ctx.moveTo(x, y + 22);
        ctx.lineTo(route, y + 22);
        ctx.lineTo(route, v - 12);
        ctx.lineTo(finish, v - 12);
      } else {
        ctx.moveTo(start, y + 41);
        ctx.bezierCurveTo(start, y + 67, finish, v - 30, finish, v - 5);
      }
      ctx.lineTo(finish, v);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(finish, v);
      ctx.lineTo(finish - 4, v - 7);
      ctx.lineTo(finish + 4, v - 7);
      ctx.fill();
      ctx.fillText(layout.back.has(edge) ? edge.label + " ↶" : edge.label,
        backward ? route - 5 : start + 4, backward ? y + 17 : y + 55);
    });
    fn.blocks.forEach(block => {
      const control = button(block.label, () => selectBlock(block.label), "graph-node");
      const [x, y] = layout.coords.get(block.label);
      control.style.left = x + "px";
      control.style.top = y + "px";
      graph.append(control);
    });
    scroll.append(graph);
    panel.append(scroll);
    const [entryX] = layout.coords.get(fn.entry);
    scroll.scrollLeft = Math.max(0, entryX + 71 - scroll.clientWidth / 2);
  } else {
    panel.append(node("p", "Large graph · choose a block to inspect its outgoing edges.", "empty"));
    const bar = node("div", undefined, "controls");
    chooser(bar, "Basic block", fn.blocks.map(b => [b.label, b.label]), selectedBlock || fn.entry, selectBlock);
    panel.append(bar);
  }
  panel.append(detail);
  selectBlock(fn.blocks.some(block => block.label === selectedBlock) ? selectedBlock : fn.entry);
}

function diagnosticsView() {
  if (!diagnostics.length) { empty("No diagnostics to show."); return; }
  for (const diagnostic of diagnostics) {
    const item = node("article", undefined, "diagnostic");
    item.append(node("strong", diagnostic.severity + " · " + diagnostic.code));
    if (diagnostic.span) item.append(button(
      diagnostic.span.path + ":" + spanLocation(diagnostic.span), () => reveal(diagnostic.span), "link-button mono"));
    item.append(node("p", diagnostic.message));
    panel.append(item);
  }
}

function paint() {
  panel.replaceChildren();
  panel.setAttribute("aria-labelledby", "tab-" + tab);
  TABS.forEach(([id]) => {
    const control = $("tab-" + id);
    control.setAttribute("aria-selected", String(tab === id));
    control.tabIndex = tab === id ? 0 : -1;
  });
  if (tab === "diagnostics") { diagnosticsView(); return; }
  const stage = {tokens: "lex", ast: "parse", symbols: "semantic", cfg: "ir"}[tab] || tab;
  const output = stages.get(stage), data = output?.data;
  if (data === undefined || data === null) {
    empty(output?.status === "running" ? "Stage running…" : output?.status === "failed" ? "Stage failed. See Diagnostics." :
      ["ir", "cfg", "llvm", "assembly"].includes(tab) ? "Compile the source to inspect this stage." : "Check or compile the source to inspect this stage.");
    return;
  }
  if (tab === "tokens") tokensView(data);
  if (tab === "ast") astView(data);
  if (tab === "symbols") symbolsView(data);
  if (tab === "ir") irInspector(data);
  if (tab === "cfg") graphView(data);
  if (tab === "llvm" || tab === "assembly") {
    const label = tab === "llvm" ? "LLVM backend input generated from student IR" : "x86-64 assembly generated by LLVM llc";
    panel.append(node("p", label, "empty"));
    codeView(data, {search: true, file: selected.filename.replace(/\.cm$/, tab === "llvm" ? ".ll" : ".s"), title: label});
  }
}

function dialog(title) {
  $("dialog-title").textContent = title;
  $("dialog-content").replaceChildren();
  $("dialog").showModal();
  return $("dialog-content");
}

$("documentation").onclick = () => {
  const content = dialog("Documentation");
  content.append(node(
    "p",
    "Compulsory compiler (cminorcc + cminor-studio-inspect) is 100% C17; this optional Studio HTTP server is Python UI infrastructure.",
    "empty"
  ));
  const items = [
    ["architecture", "C17 Architecture"],
    ["contract", "Interface Contracts"],
    ["memory", "Memory Ownership & Safety"],
    ["test-plan", "C17 Test Plan"],
  ];
  const list = node("ul");
  for (const [href, title] of items) {
    const anchor = node("a", title);
    anchor.href = "/docs/" + href;
    anchor.target = "_blank";
    anchor.rel = "noopener";
    const item = node("li");
    item.append(anchor);
    list.append(item);
  }
  content.append(list);
};

$("verification").onclick = async () => {
  const content = dialog("Verification results");
  content.append(node("p", "Reading C17 verification reports…"));
  try {
    const response = await fetch("/api/verification");
    const d = await response.json();
    if (!response.ok) throw new Error(d.error);
    content.replaceChildren();
    content.append(node(
      "p",
      "Compulsory compiler (cminorcc + cminor-studio-inspect): 100% C17. Optional Studio HTTP server: Python UI infrastructure.",
      "empty"
    ));
    const [grid, rows] = table(["Evidence", "Observed result"]);
    for (const [name, value] of [
      ["Functional acceptance", d.acceptance.passed + "/" + d.acceptance.total + " passed"],
      ["Native / rejected source", d.acceptance.positive + " / " + d.acceptance.negative],
      ["Robustness", d.robustness.total + " cases · " + d.robustness.failures + " failures · " +
        d.robustness.crashes + " crashes · " + d.robustness.timeouts + " timeouts"],
      ["Regression", d.regression || "Count unavailable"],
      ["Compulsory requirements", Object.entries(d.requirements).map(([status, count]) => count + " " + status).join(" · ")],
      ["Report file modified", new Date(d.date).toLocaleString()],
    ]) {
      const row = rows.insertRow();
      cell(row, name);
      cell(row, value);
    }
    const list = node("ul");
    d.open.forEach(row => list.append(node("li", row.id + " — " + row.issue)));
    content.append(grid, node("p", d.evidence, "empty"), node("h3", "Open obligations"), list);
  } catch (error) {
    content.replaceChildren(node("p", error.message, "diagnostic"));
  }
};

editor.addEventListener("input", () => {
  resetArtifacts();
  $("state").textContent = "Source edited";
  $("toolbar-file").textContent = selected.filename + (editor.value === selected.source ? "" : " •");
  highlight();
  cursor();
  actionState();
  paint();
});
editor.addEventListener("scroll", syncScroll);
for (const event of ["click", "keyup", "select", "focus"]) editor.addEventListener(event, cursor);
document.addEventListener("selectionchange", () => { if (document.activeElement === editor) cursor(); });
$("projector").onchange = event => {
  document.body.classList.toggle("projector", event.target.checked);
  syncScroll();
};
$("clear-console").onclick = () => { $("console-log").textContent = ""; };
$("reset").onclick = () => loadExample(selected);
$("check").onclick = () => run("check");
$("compile").onclick = () => run("compile");
$("run").onclick = () => run("run");

async function initialize() {
  buildTabs();
  stageView();
  paint();
  try {
    const response = await fetch("/api/workspace");
    if (!response.ok) throw new Error("Could not load the local workspace.");
    const data = await response.json();
    examples = data.examples;
    $("version").textContent = data.compiler;
    $("target").textContent = data.target;
    $("llvm-version").textContent = data.llvm;
    if (data.architecture) {
      $("architecture-note").textContent = "Compiler: " + data.architecture.compiler +
        " · UI: " + data.architecture.studioServer;
    }
    $("toolbar-target").textContent = data.target.split("-")[0] + " · " +
      (data.llvm.match(/LLVM version [^ ]+/)?.[0].replace(" version", "") || data.llvm);
    examples.forEach(example => {
      const item = node("li"), control = button(undefined, () => loadExample(example));
      const icon = node("span", example.runnable ? "□" : "!", "file-mark");
      icon.setAttribute("aria-hidden", "true");
      control.append(icon, document.createTextNode(example.label));
      item.append(control);
      $("examples").append(item);
    });
    loadExample(examples[0]);
  } catch (error) {
    $("state").textContent = "Workspace unavailable";
    log(error.message);
  }
}

initialize();
