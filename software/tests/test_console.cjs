const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const {setTimeout: delay} = require("node:timers/promises");

class Element {
  constructor(tag = "div", className = "") {
    Object.assign(this, {tag, className, children: [], listeners: {}, textContent: "", value: ""});
    this.classList = {add: name => { this.className += " " + name; }};
  }
  get firstElementChild() { return this.children[0]; }
  querySelector(selector) {
    const own = el => selector[0] === "." ? el.className.split(" ").includes(selector.slice(1)) : el.tag === selector;
    for (const child of this.children) {
      if (own(child)) return child;
      const found = child.querySelector(selector);
      if (found) return found;
    }
    return null;
  }
  append(...children) {
    for (const child of children) {
      child.remove();
      child.parentElement = this;
      this.children.push(child);
    }
  }
  replaceChildren(...items) {
    for (const child of [...this.children]) child.remove();
    this.append(...items);
  }
  remove() {
    if (!this.parentElement) return;
    const siblings = this.parentElement.children;
    siblings.splice(siblings.indexOf(this), 1);
    this.parentElement = null;
  }
  addEventListener(name, listener) { this.listeners[name] = listener; }
  async dispatch(name, detail = {}) {
    const event = {
      cancelable: true,
      defaultPrevented: false,
      preventDefault() { if (this.cancelable) this.defaultPrevented = true; },
      ...detail,
    };
    await this.listeners[name]?.(event);
    return event;
  }
  setSelectionRange(start, end, direction = "none") {
    Object.assign(this, {selectionStart: start, selectionEnd: end, selectionDirection: direction});
  }
  setRangeText(text, start, end, mode) {
    assert.equal(mode, "end");
    this.value = this.value.slice(0, start) + text + this.value.slice(end);
    this.setSelectionRange(start + text.length, start + text.length);
  }
}

function panel() {
  const node = new Element("section");
  const form = new Element("form");
  const input = new Element("input");
  input.maxLength = 64;
  input.setSelectionRange(0, 0);
  form.append(input, new Element("button", "send"));
  node.append(new Element("h2"), new Element("div", "device"), new Element("button", "connect"),
              new Element("div", "state"), new Element("div", "log"), form,
              new Element("button", "test"), new Element("button", "stats"), new Element("button", "clear"));
  return node;
}

class Port {
  constructor(id) { this.id = id; this.writes = []; }
  async open(options) {
    assert.equal(options.baudRate, 115200);
    this.readable = new ReadableStream({start: controller => { this.input = controller; }});
    this.writable = new WritableStream({write: bytes => {
      const line = new TextDecoder().decode(bytes);
      this.writes.push(line);
      if (line === ":id\n") this.reply("RE", "ADY " + this.id + " OLED=1\r\n");
      if (line === ":status\n") this.reply("STATUS TX=1 RX=1\r\n");
    }});
  }
  async close() { this.closed = true; }
  reply(...parts) { for (const part of parts) this.input.enqueue(new TextEncoder().encode(part)); }
}

async function testMessageInput(input) {
  input.value = "AB";
  input.setSelectionRange(1, 1);
  const type = data => input.dispatch("beforeinput", {inputType: "insertText", data});
  const paste = text => input.dispatch("paste", {clipboardData: {getData: () => text}});

  assert.equal((await type("中")).defaultPrevented, true);
  assert.equal((await type("a!")).defaultPrevented, false);
  assert.equal(input.value, "AB");

  assert.equal((await paste("x中🙂y\nz")).defaultPrevented, true);
  assert.equal(input.value, "AxyzB");
  assert.equal(input.selectionStart, 4);
  input.setSelectionRange(1, 4);
  assert.equal((await paste("🙂")).defaultPrevented, true);
  assert.equal(input.value, "AxyzB");
  assert.equal(input.selectionEnd, 4);
  assert.equal((await paste("plain text")).defaultPrevented, false);

  input.value = "A".repeat(63) + "Z";
  input.setSelectionRange(63, 64);
  await paste("中xy");
  assert.equal(input.value, "A".repeat(63) + "x");

  input.value = "A中文🙂B";
  input.setSelectionRange(5, 5);
  await input.dispatch("input", {isComposing: true, cancelable: false});
  await input.dispatch("compositionend");
  assert.equal(input.value, "AB");
  assert.equal(input.selectionStart, 1);

  input.value = "A".repeat(62) + "é🙂xyz";
  input.setSelectionRange(input.value.length, input.value.length);
  await input.dispatch("input", {cancelable: false});
  assert.equal(input.value, "A".repeat(62) + "xy");
  assert.equal(input.selectionStart, 64);
  input.value = "";
  input.setSelectionRange(0, 0);
}

async function testConsole(filename) {
  const html = fs.readFileSync(filename, "utf8");
  assert.match(html, /<html lang="en">/);
  assert.match(html, /<h1>Half Duplex VLC Transceiver<\/h1>/);
  assert.doesNotMatch(html, /\p{Script=Han}/u);
  const code = /<script>([\s\S]+)<\/script>/.exec(html)[1];
  const ports = [new Port("00000001"), new Port("00000002")];
  const panels = new Element();
  const warning = new Element();
  const doc = {
    createElement: tag => new Element(tag),
    querySelector: selector => ({"#warning": warning, "#panels": panels,
      "#panel": {content: {firstElementChild: {cloneNode: panel}}}}[selector]),
  };
  let index = 0;
  const serial = {requestPort: async () => ports[index++], addEventListener() {}};
  vm.runInNewContext(code, {
    document: doc, location: {search: ""}, window: {isSecureContext: true},
    navigator: {serial}, URLSearchParams, TextEncoder, TextDecoder, setTimeout, clearTimeout,
  });
  const [a, b] = panels.children;
  assert.equal(a.querySelector("input").disabled, true);
  await a.querySelector(".connect").dispatch("click");
  await b.querySelector(".connect").dispatch("click");
  await delay(5);
  assert.match(a.querySelector(".device").textContent, /00000001/);
  assert.match(b.querySelector(".device").textContent, /00000002/);
  assert.equal(a.querySelector("input").disabled, false);
  await testMessageInput(a.querySelector("input"));
  await testMessageInput(b.querySelector("input"));

  const sentBeforeInvalid = ports[0].writes.length;
  a.querySelector("input").value = "invalid中";
  await a.querySelector("form").dispatch("submit");
  assert.equal(ports[0].writes.length, sentBeforeInvalid);
  assert.match(a.querySelector(".state").textContent, /printable ASCII/);

  a.querySelector("input").value = "<Hello world!>";
  await a.querySelector("form").dispatch("submit");
  await delay(5);
  assert.equal(ports[0].writes.at(-1), ":send <Hello world!>\n");
  assert.equal(a.querySelector("input").disabled, true);
  ports[0].reply("QUEUED 42\r\nTX 42\r\n", "ACK 42\r\n");
  ports[1].reply("RX 42 <Hello ", "world!>\r\n");
  await delay(5);
  assert.match(a.querySelector(".state").textContent, /Delivered/);
  assert.equal(b.querySelector(".received").children[1].textContent, "<Hello world!>");

  await b.querySelector(".test").dispatch("click");
  await delay(5);
  assert.equal(ports[1].writes.at(-1), ":send 00 / 55 / FF\n");
  ports[1].reply("QUEUED 12\r\nTX 12\r\nACK 12\r\n");
  ports[0].reply("RX 12 00 / 55 / FF\r\n");
  await delay(5);
  assert.match(b.querySelector(".state").textContent, /Delivered/);
  assert.equal(a.querySelector(".received").children[0].textContent, "Received · #12");
  assert.equal(a.querySelector(".received").children[1].textContent, "00 / 55 / FF");

  await b.querySelector(".test").dispatch("click");
  await delay(5);
  ports[1].reply("QUEUED 13\r\nRETRY 13 1\r\nFAILED 13\r\n");
  await delay(5);
  assert.match(b.querySelector(".state").textContent, /Delivery failed/);
  assert.equal(b.querySelector("input").disabled, false);

  await a.querySelector(".stats").dispatch("click");
  await delay(5);
  assert.equal(ports[0].writes.at(-1), ":status\n");
  await a.querySelector(".connect").dispatch("click");
  assert.equal(ports[0].closed, true);
  assert.equal(a.querySelector("input").disabled, true);
  assert.equal(b.querySelector("input").disabled, false);
  await b.querySelector(".connect").dispatch("click");
  console.log(`PASS ${filename}: ASCII input, paste, IME cleanup, serial sessions, text, retries, statistics, disconnect.`);
}
testConsole("console.html")
  .catch(error => { console.error(error); process.exitCode = 1; });
