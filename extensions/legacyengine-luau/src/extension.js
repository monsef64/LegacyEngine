'use strict';
const vscode = require('vscode');
const fs = require('node:fs/promises');
const path = require('node:path');
const {scanExports} = require('./exports');
const CONFIG = 'luau-lsp.types.definitionFiles';
const generated = '.legacyengine/luau';
const components = new Set(['GameObject','Transform','RigidBody','Collider','MeshRenderer','ObjectName','LuauScript','Camera','AudioSource','AudioListener','DirectionalLight','PointLight','SpotLight','Skybox','CharacterController','NavMeshObstacle','NavMeshAgent','TPSCamera','FPSCamera','Raycast','Animation','Animator','ParticleSystem','Laser','LightShafts','Water','BoneAttachment','Vehicle','CloudSystem','River','Fog','CameraEffects','Recoil','Decal','Timer']);
const aliases = {number:'number',float:'number',int:'number',integer:'number',bool:'boolean',boolean:'boolean',string:'string',Vector3:'Vector3',Asset:'string',AudioClip:'string',Texture:'string',Prefab:'string',AnimationClip:'string'};
let output, timer, queue = Promise.resolve();
const configured = new Set();
function report(error) { output.appendLine(String(error.stack || error)); vscode.window.showErrorMessage('LegacyEngine Luau: ' + error.message); }
async function workspace() {
    const folders = vscode.workspace.workspaceFolders || [];
    if (folders.length === 1) return folders[0];
    return vscode.window.showWorkspaceFolderPick({placeHolder: 'Select the LegacyEngine project root'});
}
async function refresh(folder, context) {
    if (!vscode.workspace.isTrusted) return;
    const settings = vscode.workspace.getConfiguration(undefined, folder.uri);
    const mapping = settings.get(CONFIG, {});
    if (!mapping || Array.isArray(mapping) || typeof mapping !== 'object') throw new Error('Update JohnnyMorganz.luau-lsp to version 1.70.1 or newer (definitionFiles must be an object).');
    const base = await fs.readFile(context.asAbsolutePath('definitions/legacyengine.d.luau'), 'utf8');
    const reserved = new Set([...base.matchAll(/^declare (?:function )?(\w+)[(:]/gm)].map(m => m[1]));
    for (const keyword of 'and break do else elseif end false for function if in local nil not or repeat return then true until while continue type export declare'.split(' ')) reserved.add(keyword);
    const fields = new Map();
    const files = await vscode.workspace.findFiles(new vscode.RelativePattern(folder, '**/*.{luau,lua,ls}'), '**/{.git,.legacyengine,node_modules,build}/**', 10001);
    if (files.length > 10000) throw new Error('Too many script files; open a smaller project workspace.');
    for (const uri of files) {
        if (/\.d\.(lua|luau)$/.test(uri.path)) continue;
        const bytes = await vscode.workspace.fs.readFile(uri);
        if (bytes.length > 65536) { output.appendLine('Skipped oversized script: ' + uri.fsPath); continue; }
        for (const field of scanExports(Buffer.from(bytes).toString('utf8'))) {
            const alias = aliases[field.type];
            const type = alias ? alias + (field.optional ? '?' : '') : (components.has(field.type) ? field.type + '?' : undefined);
            if (!type || reserved.has(field.name) || ['onStart','onUpdate','onFixedUpdate','onDestroy','onCollisionEnter','onCollisionStay','onCollisionExit','onTriggerEnter','onTriggerStay','onTriggerExit'].includes(field.name)) continue;
            if (!fields.has(field.name)) fields.set(field.name, new Set());
            fields.get(field.name).add(type);
        }
    }
    let inspector = '-- Generated project Inspector globals. Do not execute or edit.\n';
    for (const [name, types] of [...fields.entries()].sort(([a],[b]) => a.localeCompare(b))) {
        if (types.size > 1) output.appendLine(`Inspector name ${name} has multiple types; using a workspace-wide union.`);
        inspector += `declare ${name}: ${[...types].sort().join(' | ')}\n`;
    }
    const directory = path.join(folder.uri.fsPath, generated);
    await fs.mkdir(directory, {recursive:true});
    await fs.writeFile(path.join(directory, 'legacyengine.d.luau'), base);
    await fs.writeFile(path.join(directory, 'inspector.d.luau'), inspector);
    const definitions = {...mapping, LegacyEngine: generated + '/legacyengine.d.luau', LegacyEngineInspector: generated + '/inspector.d.luau'};
    if (JSON.stringify(mapping) !== JSON.stringify(definitions)) await settings.update(CONFIG, definitions, vscode.ConfigurationTarget.WorkspaceFolder);
    configured.add(folder.uri.toString());
    output.appendLine(`Refreshed ${fields.size} Inspector globals for ${folder.name}.`);
}
function schedule(context) {
    clearTimeout(timer);
    timer = setTimeout(() => {
        for (const folder of vscode.workspace.workspaceFolders || []) {
            if (configured.has(folder.uri.toString())) queue = queue.then(() => refresh(folder, context)).catch(report);
        }
    }, 400);
}
function activate(context) {
    output = vscode.window.createOutputChannel('LegacyEngine Luau');
    context.subscriptions.push(output);
    context.subscriptions.push(vscode.commands.registerCommand('legacyengineLuau.configure', async () => {
        try {
            if (!vscode.workspace.isTrusted) throw new Error('Trust the project workspace before configuring it.');
            const folder = await workspace();
            if (!folder || folder.uri.scheme !== 'file') return;
            const choice = await vscode.window.showInformationMessage('Configure this folder for LegacyEngine and luau-lsp? This writes engine/Inspector definitions and merges VS Code workspace settings.', {modal:true}, 'Configure');
            if (choice !== 'Configure') return;
            const settings = vscode.workspace.getConfiguration(undefined, folder.uri);
            await settings.update('luau-lsp.platform.type', 'standard', vscode.ConfigurationTarget.WorkspaceFolder);
            await settings.update('luau-lsp.sourcemap.enabled', false, vscode.ConfigurationTarget.WorkspaceFolder);
            const associations = settings.get('files.associations', {});
            await settings.update('files.associations', {...associations, '*.luau':'luau', '*.lua':'luau', '*.ls':'luau'}, vscode.ConfigurationTarget.WorkspaceFolder);
            await refresh(folder, context);
            vscode.window.showInformationMessage('LegacyEngine Luau definitions configured. Restart Luau Language Server if it has not reloaded definitions.');
        } catch (error) { report(error); }
    }));
    context.subscriptions.push(vscode.commands.registerCommand('legacyengineLuau.refresh', async () => {
        try { const folder = await workspace(); if (folder) await refresh(folder, context); } catch (error) { report(error); }
    }));
    for (const folder of vscode.workspace.workspaceFolders || []) {
        const mapping = vscode.workspace.getConfiguration(undefined, folder.uri).get(CONFIG, {});
        if (mapping && mapping.LegacyEngine === generated + '/legacyengine.d.luau') configured.add(folder.uri.toString());
    }
    const watcher = vscode.workspace.createFileSystemWatcher('**/*.{luau,lua,ls}');
    const changed = uri => { if (!uri.path.includes('/.legacyengine/')) schedule(context); };
    context.subscriptions.push(watcher, watcher.onDidChange(changed), watcher.onDidCreate(changed), watcher.onDidDelete(changed));
    context.subscriptions.push({dispose: () => clearTimeout(timer)});
}
module.exports = {activate};
