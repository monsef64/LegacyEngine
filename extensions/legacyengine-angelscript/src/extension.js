'use strict';
const vscode = require('vscode');
const path = require('path');
const fs = require('fs');
const { spawn } = require('child_process');
const api = require('./api.json');
const language = 'legacyengine-angelscript';
const selector = { language, scheme: 'file' };
const keywords = 'void bool int int8 int16 int64 uint uint8 uint16 uint64 float double string auto const class interface enum namespace return if else for while do break continue switch case default true false null is cast private protected shared override final in out inout'.split(' ');
// Offset-preserving mask: navigation and lightweight checks ignore strings/comments.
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
        value => value.replace(/[^\r\n]/g, ' '));
}
function symbols(document) {
    const source = mask(document.getText());
    const result = [];
    const declaration = /\b([A-Za-z_]\w*)(?:\s*[@&]\s*|\s+)([A-Za-z_]\w*)\s*(?=\(|[=;,\)\[])/g;
    let m;
    while ((m = declaration.exec(source))) {
        if (['return', 'else', 'case', 'namespace'].includes(m[1])) continue;
        const offset = m.index + m[0].lastIndexOf(m[2]);
        const functionLike = source.slice(declaration.lastIndex).trimStart().startsWith('(');
        result.push({ name: m[2], type: m[1], offset, functionLike,
            signature: document.lineAt(document.positionAt(offset)).text.trim() });
    }
    return result;
}
function rangeAt(doc, offset, length) {
    return new vscode.Range(doc.positionAt(offset), doc.positionAt(offset + length));
}
function receiverType(document, position) {
    const text = mask(document.getText(new vscode.Range(new vscode.Position(0, 0), position)));
    const namespace = /\b(Input|Physics|Scene|Levels|Tasks|Events|SaveData)\s*::\s*\w*$/.exec(text);
    if (namespace) return namespace[1];
    if (/\bself\s*\.\s*(position|scale)\s*\.\s*\w*$/.test(text)) return 'Vector3';
    const match = /(\w+)\s*\.\s*\w*$/.exec(text);
    if (!match) return null;
    if (match[1] === 'self') return 'GameObject';
    return symbols(document).filter(s => s.name === match[1] && s.offset < document.offsetAt(position)).pop()?.type;
}
function entryFor(document, position, word) {
    const type = receiverType(document, position);
    if (type) return (api[type] || []).find(e => e.name === word);
    return [...api.globals, ...api.callbacks].find(e => e.name === word);
}
function markdown(entry) {
    return new vscode.MarkdownString().appendCodeblock(entry.signature, 'cpp').appendText(entry.doc);
}
function activate(context) {
    const diagnostics = vscode.languages.createDiagnosticCollection(language);
    const output = vscode.window.createOutputChannel('LegacyEngine AngelScript');
    const jobs = new Map();
    const timers = new Map();
    const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 10);
    status.command = 'legacyengineAS.check';
    context.subscriptions.push(diagnostics, output, status);
    function showStatus(text) {
        status.text = 'AS: ' + text;
        status.tooltip = 'LegacyEngine AngelScript — click to compile-check the current buffer';
        if (vscode.window.activeTextEditor?.document.languageId === language) status.show();
        else status.hide();
    }
    function compilerFor(doc) {
        const folder = vscode.workspace.getWorkspaceFolder(doc.uri);
        const configured = vscode.workspace.getConfiguration('legacyengineAS', doc.uri).get('compilerPath', '');
        if (configured) return path.isAbsolute(configured) ? configured : null;
        if (!folder) return null;
        const exe = process.platform === 'win32' ? 'LegacyScriptCheck.exe' : 'LegacyScriptCheck';
        return [path.join(folder.uri.fsPath, 'build', exe), path.join(folder.uri.fsPath, exe)].find(p => fs.existsSync(p));
    }
    function localDiagnostics(doc) {
        const text = doc.getText();
        const result = [];
        const add = (offset, length, message, severity = vscode.DiagnosticSeverity.Error) => {
            const d = new vscode.Diagnostic(rangeAt(doc, offset, length), message, severity);
            d.source = 'LegacyEngine'; result.push(d);
        };
        if (Buffer.byteLength(text, 'utf8') > 65536) add(0, 1, 'Script exceeds the 64 KiB source limit.');
        const clean = mask(text);
        let m;
        const old = /\bvoid\s+(onAwake|onStart|onUpdate|onFixedUpdate|onDestroy)\s*\(/g;
        while ((m = old.exec(clean))) {
            const offset = m.index + m[0].indexOf(m[1]);
            const d = new vscode.Diagnostic(rangeAt(doc, offset, m[1].length), `Rename ${m[1]} to ${m[1].slice(2)}.`, vscode.DiagnosticSeverity.Error);
            d.code = 'rename-callback'; d.source = 'LegacyEngine'; result.push(d);
        }
        const self = /\bGameObject\s*@\s*self\b/g;
        while ((m = self.exec(clean))) add(m.index, m[0].length, 'self is injected by the engine; do not redeclare it.');
        const copy = /\bself\s*\.\s*(position|scale)\s*\.\s*[xyz]\s*(?:\+\+|--|[+*/-]?=(?!=))/g;
        while ((m = copy.exec(clean))) add(m.index, m[0].length, 'Transform getters return copies. Modify a Vector3 variable, then assign the whole property back.', vscode.DiagnosticSeverity.Warning);
        const include = /^\s*#\s*include\b/gm;
        while ((m = include.exec(clean))) add(m.index, m[0].length, 'LegacyEngine does not provide an include/package loader.');
        return result;
    }
    function cancel(key) {
        clearTimeout(timers.get(key)); timers.delete(key);
        jobs.get(key)?.kill(); jobs.delete(key);
    }
    function check(doc, explicit = false) {
        if (doc.languageId !== language || doc.uri.scheme !== 'file' || doc.isClosed) return;
        const key = doc.uri.toString();
        cancel(key);
        const version = doc.version;
        const local = localDiagnostics(doc);
        diagnostics.set(doc.uri, local);
        if (Buffer.byteLength(doc.getText(), 'utf8') > 65536) { showStatus('source too large'); return; }
        if (!vscode.workspace.isTrusted) { showStatus('workspace untrusted'); return; }
        const executable = compilerFor(doc);
        if (!executable) {
            showStatus('checker not configured');
            if (explicit) vscode.window.showWarningMessage('Build LegacyScriptCheck and set legacyengineAS.compilerPath to its absolute path. Only lightweight checks are currently available.');
            return;
        }
        // Never use a shell or construct commands from source/file names.
        const child = spawn(executable, [], { windowsHide: true, stdio: ['pipe', 'pipe', 'pipe'] });
        jobs.set(key, child);
        showStatus('checking…');
        let stdout = '', stderr = '', aborted = false;
        const timeout = setTimeout(() => { aborted = true; child.kill(); },
            Math.max(500, Math.min(30000, vscode.workspace.getConfiguration('legacyengineAS', doc.uri).get('compilerTimeout', 5000))));
        const collect = stream => chunk => {
            if (stdout.length + stderr.length > 1024 * 1024) { aborted = true; child.kill(); return; }
            if (stream === 'out') stdout += chunk; else stderr += chunk;
        };
        child.stdout.on('data', collect('out')); child.stderr.on('data', collect('err'));
        child.stdin.on('error', () => {});
        child.on('error', error => { stderr += error.message; });
        child.on('close', code => {
            clearTimeout(timeout);
            if (jobs.get(key) !== child) return;
            jobs.delete(key);
            if (doc.isClosed || doc.version !== version) return;
            if (aborted || code === null || code > 1 || stderr) {
                output.appendLine(stderr || 'Compiler check timed out or output limit exceeded.');
                showStatus('compiler unavailable');
                if (explicit) vscode.window.showWarningMessage('AngelScript check failed to complete. See LegacyEngine AngelScript output.');
                return;
            }
            const native = [];
            for (const line of stdout.split(/\r?\n/)) {
                const m = /^([012])\t(\d+)\t(\d+)\t(.*)$/.exec(line);
                if (!m) continue;
                const row = Math.min(doc.lineCount - 1, Math.max(0, Number(m[2]) - 1));
                // SDK columns count UTF-8 bytes; VS Code positions are UTF-16.
                const lineText = doc.lineAt(row).text;
                const column = Buffer.from(lineText).subarray(0, Math.max(0, Number(m[3]) - 1)).toString('utf8').length;
                const pos = new vscode.Position(row, Math.min(column, lineText.length));
                const range = doc.getWordRangeAtPosition(pos) || new vscode.Range(pos, pos);
                const d = new vscode.Diagnostic(range, m[4], Number(m[1]) === 0 ? vscode.DiagnosticSeverity.Error : Number(m[1]) === 1 ? vscode.DiagnosticSeverity.Warning : vscode.DiagnosticSeverity.Information);
                d.source = 'AngelScript compiler'; native.push(d);
            }
            diagnostics.set(doc.uri, [...local, ...native]);
            showStatus(code === 0 ? 'compile OK' : 'compile errors');
        });
        child.stdin.end(doc.getText(), 'utf8');
    }
    function schedule(doc) {
        if (doc.languageId !== language) return;
        const key = doc.uri.toString(); cancel(key);
        diagnostics.set(doc.uri, localDiagnostics(doc));
        if (vscode.workspace.getConfiguration('legacyengineAS', doc.uri).get('checkOnChange', true)) {
            timers.set(key, setTimeout(() => check(doc), 500));
        } else showStatus('buffer changed');
    }
    context.subscriptions.push(
        vscode.commands.registerCommand('legacyengineAS.check', () => { const d = vscode.window.activeTextEditor?.document; if (d) check(d, true); }),
        vscode.commands.registerCommand('legacyengineAS.reference', () => vscode.env.openExternal(vscode.Uri.parse('https://github.com/monsef64/LegacyEngine/blob/main/docs/scripting-reference.md'))),
        vscode.workspace.onDidChangeTextDocument(e => schedule(e.document)),
        vscode.workspace.onDidOpenTextDocument(schedule),
        vscode.workspace.onDidSaveTextDocument(d => check(d)),
        vscode.workspace.onDidCloseTextDocument(d => { cancel(d.uri.toString()); diagnostics.delete(d.uri); }),
        vscode.workspace.onDidGrantWorkspaceTrust(() => vscode.workspace.textDocuments.forEach(schedule)),
        vscode.workspace.onDidChangeConfiguration(e => { if (e.affectsConfiguration('legacyengineAS')) vscode.workspace.textDocuments.forEach(schedule); }),
        vscode.window.onDidChangeActiveTextEditor(e => { if (e?.document.languageId === language) { showStatus('ready'); schedule(e.document); } else status.hide(); }),
        { dispose() { for (const key of new Set([...jobs.keys(), ...timers.keys()])) cancel(key); } }
    );
    context.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, {
        provideCompletionItems(doc, pos) {
            const type = receiverType(doc, pos);
            const entries = type ? api[type] || [] : [...api.globals, ...api.callbacks];
            const items = entries.filter((e,i,all) => e.name !== 'GetComponent' || i === all.findIndex(v => v.name === e.name)).map(e => {
                const c = new vscode.CompletionItem(e.name, e.params === null ? vscode.CompletionItemKind.Property : vscode.CompletionItemKind.Function);
                c.detail = e.signature; c.documentation = markdown(e);
                if (e.params !== null) c.insertText = new vscode.SnippetString(e.name + '(' + e.params.map(argumentSnippet).join(', ') + ')');
                if (e.name === 'GetComponent') {
                    c.detail = 'GetComponent(@handle) — 33 typed output overloads';
                    c.insertText = new vscode.SnippetString('GetComponent(@${1:component})');
                }
                return c;
            });
            if (!type) {
                for (const s of symbols(doc)) { const c = new vscode.CompletionItem(s.name, s.functionLike ? vscode.CompletionItemKind.Function : vscode.CompletionItemKind.Variable); c.detail = s.signature; items.push(c); }
                items.push(...keywords.map(k => new vscode.CompletionItem(k, vscode.CompletionItemKind.Keyword)));
                for (const name of ['Input','Physics','Scene','Levels','Tasks','Events','SaveData']) items.push(new vscode.CompletionItem(name, vscode.CompletionItemKind.Module));
                for (const type of Object.keys(api).filter(k => !['globals','callbacks','Input','Physics','Scene','Levels','Tasks','Events','SaveData','string','Vector3'].includes(k))) items.push(new vscode.CompletionItem(type, vscode.CompletionItemKind.Class));
            }
            return items;
        }
    }, '.', ':'));
    context.subscriptions.push(vscode.languages.registerHoverProvider(selector, {
        provideHover(doc, pos) {
            const range = doc.getWordRangeAtPosition(pos); if (!range) return;
            const word = doc.getText(range); const e = entryFor(doc, range.end, word);
            if (e) return new vscode.Hover(markdown(e), range);
            const s = symbols(doc).find(s => s.name === word);
            if (s) return new vscode.Hover(new vscode.MarkdownString().appendCodeblock(s.signature, 'cpp'), range);
        }
    }));
    context.subscriptions.push(vscode.languages.registerSignatureHelpProvider(selector, {
        provideSignatureHelp(doc, pos) {
            const prefix = mask(doc.getText(new vscode.Range(new vscode.Position(0, 0), pos)));
            let depth = 0, commas = 0, i = prefix.length - 1;
            for (; i >= 0; --i) {
                if (prefix[i] === ')') depth++;
                if (prefix[i] === '(') { if (depth === 0) break; depth--; }
                if (prefix[i] === ',' && depth === 0) commas++;
            }
            if (i < 0) return;
            const match = /(\w+)\s*$/.exec(prefix.slice(0, i)); if (!match) return;
            const end = doc.positionAt(i);
            const e = entryFor(doc, end, match[1]);
            if (!e || e.params === null) return;
            const overloads = match[1] === 'GetComponent' ? api.GameObject.filter(v => v.name === 'GetComponent') : [e];
            const handle = /@\s*(\w*)$/.exec(prefix.slice(i+1))?.[1];
            const type = symbols(doc).filter(s => s.name === handle && s.offset < doc.offsetAt(pos)).pop()?.type;
            const help = new vscode.SignatureHelp();
            help.signatures = overloads.map(v => {
                const signature = new vscode.SignatureInformation(v.signature,v.doc);
                signature.parameters = v.params.map(p => new vscode.ParameterInformation(p)); return signature;
            });
            help.activeSignature = Math.max(0,overloads.findIndex(v => v.params[0]?.startsWith(type+'@')));
            help.activeParameter = match[1] === 'GetComponent' ? 0 : Math.min(commas,Math.max(0,e.params.length-1));
            return help;
        }
    }, '(', ','));
    context.subscriptions.push(vscode.languages.registerDefinitionProvider(selector, {
        provideDefinition(doc, pos) {
            const word = doc.getText(doc.getWordRangeAtPosition(pos));
            const matches = symbols(doc).filter(s => s.name === word);
            return matches.map(s => new vscode.Location(doc.uri, rangeAt(doc, s.offset, s.name.length)));
        }
    }));
    context.subscriptions.push(vscode.languages.registerDocumentSymbolProvider(selector, {
        provideDocumentSymbols(doc) {
            return symbols(doc).map(s => new vscode.DocumentSymbol(s.name, s.type, s.functionLike ? vscode.SymbolKind.Function : vscode.SymbolKind.Variable,
                rangeAt(doc, s.offset, s.name.length), rangeAt(doc, s.offset, s.name.length)));
        }
    }));
    context.subscriptions.push(vscode.languages.registerCodeActionsProvider(selector, {
        provideCodeActions(doc, range, actionContext) {
            return actionContext.diagnostics.filter(d => d.code === 'rename-callback').map(d => {
                const old = doc.getText(d.range);
                const fix = new vscode.CodeAction('Rename to ' + old.slice(2), vscode.CodeActionKind.QuickFix);
                fix.edit = new vscode.WorkspaceEdit(); fix.edit.replace(doc.uri, d.range, old.slice(2)); fix.diagnostics = [d]; fix.isPreferred = true; return fix;
            });
        }
    }, { providedCodeActionKinds: [vscode.CodeActionKind.QuickFix] }));
    vscode.workspace.textDocuments.forEach(schedule);
}
exports.activate = activate;
