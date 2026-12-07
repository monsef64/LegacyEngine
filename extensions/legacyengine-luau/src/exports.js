// Conservative standard Lua/Luau global-default scanner for editor tooling.
// The engine's native Luau AST, not this lightweight index, is authoritative.
'use strict';
function scanExports(text) {
    const mask = text.split('');
    function hide(start, end) { for (let n = start; n < end; ++n) if (text[n] !== '\n' && text[n] !== '\r') mask[n] = ' '; }
    function longEnd(start) {
        const match = /^\[(=*)\[/.exec(text.slice(start));
        if (!match) return null;
        const end = text.indexOf(']' + match[1] + ']', start + match[0].length);
        return end < 0 ? text.length : end + match[1].length + 2;
    }
    for (let i = 0; i < text.length;) {
        const start = i;
        if (text.startsWith('--', i)) {
            const newline = text.indexOf('\n', i);
            i = longEnd(i + 2) ?? (newline < 0 ? text.length : newline);
            hide(start, i);
        } else if (['"', "'", '`'].includes(text[i])) {
            const quote = text[i++];
            while (i < text.length) {
                if (text[i] === '\\') { i += 2; continue; }
                if (text[i++] === quote) break;
            }
            hide(start, Math.min(i, text.length));
        } else {
            const end = longEnd(i);
            if (end !== null) { hide(i, end); i = end; } else ++i;
        }
    }
    const code = mask.join('').split('\n');
    const original = text.split('\n');
    const fields = new Map(), locals = new Set(), stack = [];
    let braces = 0, parens = 0, pendingDo = 0;
    for (let line = 0; line < code.length; ++line) {
        const visible = code[line];
        if (!stack.length && !braces && !parens) {
            const local = /^[\t ]*local[\t ]+([A-Za-z_]\w*)/.exec(visible);
            if (local) {
                const names = visible.replace(/^[\t ]*local[\t ]+/, '').split('=')[0];
                for (const part of names.split(',')) { const name = /^\s*(\w+)/.exec(part); if (name) locals.add(name[1]); }
            }
            const match = /^[\t ]*([A-Za-z_]\w*)[\t ]*=(?!=)/.exec(visible);
            if (match && !locals.has(match[1])) {
                const name = match[1], rhs = original[line].slice(match[0].length).trim();
                fields.delete(name);
                let type, optional = false;
                const assertion = /^nil\s*::\s*([A-Za-z_]\w*)\s*\?\s*;?\s*(?:--.*)?$/.exec(rhs);
                if (assertion) { type = assertion[1]; optional = true; }
                else
                if (/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?\s*(?:;?\s*(?:--.*)?)?$/i.test(rhs)) type = 'number';
                else if (/^(true|false)\s*(?:;?\s*(?:--.*)?)?$/.test(rhs)) type = 'boolean';
                else if (/^nil\s*(?:;?\s*(?:--.*)?)?$/.test(rhs)) type = 'GameObject';
                else if (/^(?:["']|\[(?:=*)\[)/.test(rhs)) type = 'string';
                else if (/^Vector3\s*\(/.test(rhs)) type = 'Vector3';
                else if (/^(AudioClip|AnimationClip|Prefab)\s*\(/.test(rhs)) type = 'string';
                else {
                    const component = /^[\w.]+\s*:\s*getComponent\s*\(\s*(\w+)\s*\)/.exec(rhs);
                    if (component) type = component[1];
                }
                if (type) fields.set(name, {type, name, optional});
            }
        }
        for (const token of visible.matchAll(/[A-Za-z_]\w*|[{}()]/g)) {
            const word = token[0];
            if (word === '{') ++braces;
            else if (word === '}') braces = Math.max(0, braces - 1);
            else if (word === '(') ++parens;
            else if (word === ')') parens = Math.max(0, parens - 1);
            else if (['function','if','for','while','repeat'].includes(word)) {
                stack.push(word);
                if (word === 'for' || word === 'while') ++pendingDo;
            } else if (word === 'do') {
                if (pendingDo) --pendingDo; else stack.push(word);
            } else if (word === 'end' || word === 'until') stack.pop();
        }
    }
    return [...fields.values()].slice(0, 64);
}
module.exports = {scanExports};
