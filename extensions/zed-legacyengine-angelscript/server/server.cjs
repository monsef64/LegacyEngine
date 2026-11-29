'use strict';
// Dependency-free JSON-RPC/LSP over stdio. Stdout is reserved for protocol frames.
const { spawn } = require('child_process');
const path = require('path');
const api = require('./api.json');
const documents = new Map(), jobs = new Map(), timers = new Map();
let options = {}, shutdown = false, input = Buffer.alloc(0);
const MAX_MESSAGE = 2 * 1024 * 1024;
function send(value) {
    const body = JSON.stringify(value);
    process.stdout.write(`Content-Length: ${Buffer.byteLength(body)}\r\n\r\n${body}`);
}
function notify(method, params) { send({ jsonrpc: '2.0', method, params }); }
function argumentSnippet(parameter, index) {
    const name = parameter.match(/(\w+)\s*(?:=.*)?$/)?.[1] || 'value';
    const fallback = parameter.includes('=') ? parameter.slice(parameter.indexOf('=') + 1).trim() : null;
    const placeholder = '${' + (index + 1) + ':' + (fallback ?? name) + '}';
    if (fallback !== null) return placeholder;
    if (/\bstring\b/.test(parameter)) return '"' + placeholder + '"';
    return /@\s*&out\b/.test(parameter) ? '@' + placeholder : placeholder;
}
function mask(text) {
    return text.replace(/\/\*[\s\S]*?(?:\*\/|$)|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'/g,
        v => v.replace(/[^\r\n]/g, ' '));
}
function offset(text, pos) {
    let i = 0, line = 0;
    while (line < pos.line && i < text.length) { if (text[i++] === '\n') line++; }
    const end = text.indexOf('\n', i);
    return Math.min(end < 0 ? text.length : end, i + pos.character);
}
function position(text, at) {
    const before = text.slice(0, at), lines = before.split('\n');
    return { line: lines.length - 1, character: lines.at(-1).length };
}
function range(text, at, length) { return { start: position(text, at), end: position(text, at + length) }; }
function symbols(text) {
    const result = [], clean = mask(text);
    const re = /\b([A-Za-z_]\w*)(?:\s*[@&]\s*|\s+)([A-Za-z_]\w*)\s*(?=\(|[=;,\)\[])/g;
    let m;
    while ((m = re.exec(clean))) {
        if (['return', 'else', 'case', 'namespace'].includes(m[1])) continue;
        const at = m.index + m[0].lastIndexOf(m[2]);
        result.push({ name: m[2], type: m[1], at, functionLike: clean.slice(re.lastIndex).trimStart().startsWith('(') });
    }
    return result;
}
function wordAt(text, at) {
    let start = at, end = at;
    while (start > 0 && /\w/.test(text[start - 1])) start--;
    while (end < text.length && /\w/.test(text[end])) end++;
    return { name: text.slice(start, end), start, end };
}
function receiver(text, at) {
    const prefix = mask(text.slice(0, at));
    const namespace = /\b(Input|Physics|Scene|Levels|Tasks|Events|SaveData)\s*::\s*\w*$/.exec(prefix);
    if (namespace) return namespace[1];
    if (/self\s*\.\s*(position|scale)\s*\.\s*\w*$/.test(prefix)) return 'Vector3';
    const m = /(\w+)\s*\.\s*\w*$/.exec(prefix);
    if (!m) return null;
    return m[1] === 'self' ? 'GameObject' : symbols(text).filter(s => s.name === m[1] && s.at < at).at(-1)?.type;
}
function entries(text, at) {
    const type = receiver(text, at);
    return type ? api[type] || [] : [...api.globals, ...api.callbacks];
}
function doc(entry) { return { kind: 'markdown', value: '```cpp\n' + entry.signature + '\n```\n' + entry.doc }; }
function cancel(uri) {
    clearTimeout(timers.get(uri)); timers.delete(uri);
    jobs.get(uri)?.kill(); jobs.delete(uri);
}
function publish(uri, document, diagnostics) {
    if (documents.get(uri) === document) notify('textDocument/publishDiagnostics', { uri, version: document.version, diagnostics });
}
function basic(text) {
    const result = [], clean = mask(text);
    function add(at, length, message, severity = 1, code) {
        result.push({ range: range(text, at, length), message, severity, code, source: 'LegacyEngine' });
    }
    if (Buffer.byteLength(text) > 65536) add(0, 0, 'Script exceeds the 64 KiB source limit.');
    let m;
    const old = /\bvoid\s+(onAwake|onStart|onUpdate|onFixedUpdate|onDestroy)\s*\(/g;
    while ((m = old.exec(clean))) add(m.index + m[0].indexOf(m[1]), m[1].length, `Rename ${m[1]} to ${m[1].slice(2)}.`, 1, 'rename-callback');
    const self = /\bGameObject\s*@\s*self\b/g;
    while ((m = self.exec(clean))) add(m.index, m[0].length, 'self is injected by the engine; do not redeclare it.');
    const copy = /\bself\s*\.\s*(position|scale)\s*\.\s*[xyz]\s*(?:\+\+|--|[+*/-]?=(?!=))/g;
    while ((m = copy.exec(clean))) add(m.index, m[0].length, 'Transform getters return copies. Modify a Vector3, then assign the whole property back.', 2);
    const include = /^\s*#\s*include\b/gm;
    while ((m = include.exec(clean))) add(m.index, m[0].length, 'LegacyEngine does not provide an include/package loader.');
    return result;
}
function check(uri) {
    const document = documents.get(uri); if (!document) return;
    cancel(uri);
    const local = basic(document.text);
    publish(uri, document, local);
    if (Buffer.byteLength(document.text) > 65536) return;
    // No workspace executable autodiscovery: require an explicit absolute trusted path.
    if (!options.compilerPath || !path.isAbsolute(options.compilerPath)) {
        notify('window/logMessage', { type: 2, message: 'LegacyEngine: compilerPath not configured; only lightweight checks are available.' });
        return;
    }
    const child = spawn(options.compilerPath, [], { windowsHide: true, stdio: ['pipe', 'pipe', 'pipe'] });
    jobs.set(uri, child);
    let stdout = '', stderr = '', stopped = false;
    const timeout = setTimeout(() => { stopped = true; child.kill(); }, Math.max(500, Math.min(30000, Number(options.compilerTimeout) || 5000)));
    function collect(kind, chunk) {
        if (stdout.length + stderr.length > MAX_MESSAGE) { stopped = true; child.kill(); return; }
        if (kind === 'out') stdout += chunk; else stderr += chunk;
    }
    child.stdout.on('data', chunk => collect('out', chunk)); child.stderr.on('data', chunk => collect('err', chunk));
    child.on('error', error => { stderr += error.message; }); child.stdin.on('error', () => {});
    child.on('close', code => {
        clearTimeout(timeout);
        if (jobs.get(uri) !== child || documents.get(uri) !== document) return;
        jobs.delete(uri);
        if (stopped || code === null || code > 1 || stderr) {
            const message = 'Compiler check incomplete: ' + (stderr || 'timeout/output limit/process failure');
            publish(uri, document, [...local, { range: range(document.text, 0, 0), severity: 2, source: 'LegacyScriptCheck', message }]);
            return;
        }
        const diagnostics = [...local], lines = document.text.split('\n');
        for (const line of stdout.split(/\r?\n/)) {
            const m = /^([012])\t(\d+)\t(\d+)\t(.*)$/.exec(line); if (!m) continue;
            const row = Math.max(0, Math.min(lines.length - 1, Number(m[2]) - 1));
            const column = Buffer.from(lines[row]).subarray(0, Math.max(0, Number(m[3]) - 1)).toString('utf8').length;
            const start = { line: row, character: Math.min(column, lines[row].length) };
            diagnostics.push({ range: { start, end: start }, severity: Number(m[1]) + 1, source: 'AngelScript compiler', message: m[4] });
        }
        publish(uri, document, diagnostics);
    });
    child.stdin.end(document.text);
}
function schedule(uri) {
    cancel(uri); const d = documents.get(uri); if (!d) return;
    publish(uri, d, basic(d.text));
    if (options.checkOnChange !== false) timers.set(uri, setTimeout(() => check(uri), 500));
}
function handle(method, p) {
    if (method === 'initialize') {
        options = p.initializationOptions || {};
        return { capabilities: { positionEncoding: 'utf-16', textDocumentSync: { openClose: true, change: 1, save: true },
            completionProvider: { triggerCharacters: ['.', ':'] }, hoverProvider: true,
            signatureHelpProvider: { triggerCharacters: ['(', ','] }, definitionProvider: true,
            documentSymbolProvider: true, codeActionProvider: { codeActionKinds: ['quickfix'] } },
            serverInfo: { name: 'LegacyEngine AngelScript', version: '0.3.0' } };
    }
    if (method === 'shutdown') { shutdown = true; for (const uri of documents.keys()) cancel(uri); return null; }
    if (method === 'exit') process.exit(shutdown ? 0 : 1);
    if (method === 'initialized' || method === '$/cancelRequest') return null;
    if (method === 'workspace/didChangeConfiguration') {
        options = { ...options, ...(p.settings?.legacyengineAS || p.settings || {}) };
        for (const uri of documents.keys()) schedule(uri); return null;
    }
    const uri = p?.textDocument?.uri;
    if (method === 'textDocument/didOpen') {
        if (!uri?.startsWith('file:')) return null;
        documents.set(uri, { text: p.textDocument.text, version: p.textDocument.version }); schedule(uri); return null;
    }
    if (method === 'textDocument/didChange') {
        if (!documents.has(uri)) return null;
        // Advertised full synchronization: each change replaces the entire buffer.
        const changes = p.contentChanges;
        if (changes?.length) documents.set(uri, { text: changes.at(-1).text, version: p.textDocument.version });
        schedule(uri); return null;
    }
    if (method === 'textDocument/didSave') { check(uri); return null; }
    if (method === 'textDocument/didClose') {
        cancel(uri); documents.delete(uri); notify('textDocument/publishDiagnostics', { uri, diagnostics: [] }); return null;
    }
    const d = documents.get(uri); if (!d) return null;
    const text = d.text, at = p.position ? offset(text, p.position) : 0;
    if (method === 'textDocument/completion') {
        const list = entries(text, at).filter((e,i,all) => e.name !== 'GetComponent' || i === all.findIndex(v => v.name === e.name)).map(e => ({ label: e.name, detail: e.signature, documentation: doc(e), kind: e.params === null ? 10 : 3,
            insertTextFormat: 2, insertText: e.params === null ? e.name : e.name + '(' + e.params.map(argumentSnippet).join(', ') + ')' }));
        for (const item of list) if (item.label === 'GetComponent') {
            item.detail = 'GetComponent(@handle) — 33 typed output overloads';
            item.insertText = 'GetComponent(@${1:component})';
        }
        if (!receiver(text, at)) {
            list.push(...symbols(text).map(s => ({ label: s.name, detail: s.type, kind: s.functionLike ? 3 : 6 })));
            list.push({ label: 'asCharacterController', kind: 15, insertTextFormat: 2,
                insertText: 'CharacterController@ controller;\nvoid Awake() { self.GetComponent(@controller); }\nvoid FixedUpdate(float dt)\n{\n    if (controller is null || !controller.isValid()) return;\n    Vector3 direction;\n    if (Input::isButtonDown("MoveForward")) direction.z -= 1.0f;\n    if (Input::isButtonDown("MoveBackward")) direction.z += 1.0f;\n    if (Input::isButtonDown("MoveLeft")) direction.x -= 1.0f;\n    if (Input::isButtonDown("MoveRight")) direction.x += 1.0f;\n    controller.move(direction, Input::isButtonDown("Sprint"));\n    if (Input::isButtonPressed("Jump")) controller.jump();\n    $0\n}',
                documentation: 'Native CharacterController movement; configure existing components and named input actions first. No dt multiplier.' });
            for (const callback of api.callbacks) list.push({ label: 'as' + callback.name, kind: 15, insertTextFormat: 2,
                insertText: `void ${callback.name}(${callback.params.join(', ')})\n{\n    $0\n}`, documentation: callback.doc });
            for (const keyword of 'Input Physics Scene Levels Tasks Events SaveData void bool int uint float double string auto const class namespace if else for while return true false null is'.split(' ')) list.push({ label: keyword, kind: 14 });
            for (const type of Object.keys(api).filter(k => !['globals','callbacks','Input','Physics','Scene','Levels','Tasks','Events','SaveData','string','Vector3'].includes(k))) list.push({ label: type, kind: 7 });
        }
        return list;
    }
    if (method === 'textDocument/hover') {
        const word = wordAt(text, at), e = entries(text, word.end).find(e => e.name === word.name);
        if (e) return { contents: doc(e), range: range(text, word.start, word.end - word.start) };
        const s = symbols(text).find(s => s.name === word.name);
        return s ? { contents: { kind: 'plaintext', value: s.type + ' ' + s.name } } : null;
    }
    if (method === 'textDocument/signatureHelp') {
        const prefix = mask(text.slice(0, at)); let depth = 0, commas = 0, i = prefix.length - 1;
        for (; i >= 0; i--) {
            if (prefix[i] === ')') depth++;
            if (prefix[i] === '(') { if (!depth) break; depth--; }
            if (prefix[i] === ',' && !depth) commas++;
        }
        if (i < 0) return null;
        const name = /(\w+)\s*$/.exec(prefix.slice(0, i))?.[1];
        const e = entries(text, i).find(e => e.name === name && e.params !== null);
        if (!e) return null;
        const overloads = name === 'GetComponent' ? api.GameObject.filter(v => v.name === name) : [e];
        const handle = /@\s*(\w*)$/.exec(prefix.slice(i+1))?.[1];
        const type = symbols(text).filter(s => s.name === handle && s.at < at).at(-1)?.type;
        return { signatures: overloads.map(v => ({ label:v.signature,documentation:doc(v),parameters:v.params.map(label => ({label})) })),
            activeSignature:Math.max(0,overloads.findIndex(v => v.params[0]?.startsWith(type+'@'))),
            activeParameter:name === 'GetComponent' ? 0 : Math.min(commas,Math.max(0,e.params.length-1)) };
    }
    if (method === 'textDocument/definition') return symbols(text).filter(s => s.name === wordAt(text, at).name).map(s => ({ uri, range: range(text, s.at, s.name.length) }));
    if (method === 'textDocument/documentSymbol') return symbols(text).map(s => ({ name: s.name, detail: s.type, kind: s.functionLike ? 12 : 13, range: range(text, s.at, s.name.length), selectionRange: range(text, s.at, s.name.length) }));
    if (method === 'textDocument/codeAction') return (p.context.diagnostics || []).filter(d => d.code === 'rename-callback').map(d => {
        const old = text.slice(offset(text, d.range.start), offset(text, d.range.end));
        return { title: 'Rename to ' + old.slice(2), kind: 'quickfix', diagnostics: [d], isPreferred: true,
            edit: { documentChanges: [{ textDocument: { uri, version: d.version ?? documents.get(uri).version }, edits: [{ range: d.range, newText: old.slice(2) }] }] } };
    });
    return undefined;
}
process.stdin.on('data', chunk => {
    input = Buffer.concat([input, chunk]);
    while (input.length) {
        const end = input.indexOf('\r\n\r\n');
        if (end < 0) { if (input.length > 8192) process.exit(1); break; }
        const header = /(?:^|\r\n)Content-Length:\s*(\d+)/i.exec(input.subarray(0, end).toString());
        if (!header || Number(header[1]) > MAX_MESSAGE) process.exit(1);
        const size = Number(header[1]); if (input.length < end + 4 + size) break;
        const body = input.subarray(end + 4, end + 4 + size); input = input.subarray(end + 4 + size);
        let message;
        try { message = JSON.parse(body.toString()); }
        catch { send({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } }); continue; }
        try {
            const result = handle(message.method, message.params);
            if (message.id !== undefined) send({ jsonrpc: '2.0', id: message.id, ...(result === undefined ? { error: { code: -32601, message: 'Method not found' } } : { result }) });
        } catch (error) {
            if (message.id !== undefined) send({ jsonrpc: '2.0', id: message.id, error: { code: -32603, message: error.message } });
            else notify('window/logMessage', { type: 1, message: error.message });
        }
    }
});
process.stdin.on('end', () => { for (const uri of documents.keys()) cancel(uri); process.exit(0); });
process.stdout.on('error', () => process.exit(0));
