"use strict";
// Small, dependency-free lexical readers for the SDK audit. These readers
// deliberately reject unsupported binding expressions instead of guessing.

function tokens(source, {cpp = false} = {}) {
    const out = [];
    let i = 0;
    const emit = (value, start, kind = "punct") => out.push({value, start, end: i, kind});
    function quoted(quote) {
        const start = i++;
        let value = "";
        while (i < source.length) {
            const c = source[i++];
            if (c === quote) { emit(value, start, "string"); return; }
            if (c === "\\") {
                const next = source[i++];
                // Native names never need escapes. Preserve escaped spellings
                // as non-identifiers rather than accidentally proving them.
                value += "\\" + next;
            } else value += c;
        }
        throw new Error("Unterminated quoted string at " + start);
    }
    function template() {
        const start = i++;
        emit("`", start, "template");
        while (i < source.length) {
            const c = source[i++];
            if (c === "\\") { i++; continue; }
            if (c === "`") { emit("`", i - 1, "template"); return; }
            if (c === "$" && source[i] === "{") {
                i++; emit("{", i - 1);
                code(true);
            }
        }
        throw new Error("Unterminated template at " + start);
    }
    function regexAllowed() {
        const previous = out.at(-1)?.value;
        if (previous === undefined || /^(?:[({\[,:;=!?]|=>|&&|\|\||\?\?|return|throw|case|yield|await|else|do)$/.test(previous)) return true;
        if (previous !== ")") return false;
        let depth = 1;
        for (let j = out.length - 2; j >= 0; j--) {
            if (out[j].value === ")") depth++;
            if (out[j].value === "(" && --depth === 0)
                return ["if", "while", "for", "with", "switch", "catch"].includes(out[j - 1]?.value);
        }
        return false;
    }
    function code(interpolation = false) {
        let braces = 0;
        while (i < source.length) {
            const c = source[i], next = source[i + 1], start = i;
            if (/\s/.test(c)) { i++; continue; }
            if (c === "/" && next === "/") {
                i += 2; while (i < source.length && source[i] !== "\n") i++;
                continue;
            }
            if (c === "/" && next === "*") {
                const end = source.indexOf("*/", i + 2);
                if (end < 0) throw new Error("Unterminated comment at " + start);
                i = end + 2; continue;
            }
            if (cpp && c === "R" && next === '"') {
                const open = source.indexOf("(", i + 2);
                if (open < 0 || open - i > 18) throw new Error("Invalid C++ raw string");
                const delimiter = source.slice(i + 2, open);
                const end = source.indexOf(")" + delimiter + '"', open + 1);
                if (end < 0) throw new Error("Unterminated C++ raw string");
                i = end + delimiter.length + 2;
                emit(source.slice(open + 1, end), start, "string"); continue;
            }
            if (c === '"' || c === "'") { quoted(c); continue; }
            if (c === "`" && !cpp) { template(); continue; }
            if (c === "/" && !cpp && regexAllowed()) {
                i++; let escaped = false, bracket = false, closed = false;
                while (i < source.length) {
                    const r = source[i++];
                    if (escaped) { escaped = false; continue; }
                    if (r === "\\") { escaped = true; continue; }
                    if (r === "[") bracket = true;
                    if (r === "]") bracket = false;
                    if (r === "/" && !bracket) { closed = true; break; }
                    if (r === "\n") throw new Error("Unterminated regular expression at " + start);
                }
                if (!closed) throw new Error("Unterminated regular expression at " + start);
                while (/[A-Za-z]/.test(source[i] ?? "")) i++;
                emit("<regexp>", start, "regexp"); continue;
            }
            if (/[A-Za-z_$]/.test(c)) {
                i++; while (/[\w$]/.test(source[i] ?? "")) i++;
                emit(source.slice(start, i), start, "identifier"); continue;
            }
            if (/[0-9]/.test(c)) {
                i++; while (/[\w.]/.test(source[i] ?? "")) i++;
                emit(source.slice(start, i), start, "number"); continue;
            }
            const operator = ["===", "!==", "...", "=>", "?.", "==", "!=", "<=", ">=", "&&", "||", "??", "++", "--", "::"].find(op => source.startsWith(op, i));
            if (operator) { i += operator.length; emit(operator, start); continue; }
            i++; emit(c, start);
            if (c === "{") braces++;
            if (c === "}") {
                if (interpolation && braces === 0) return;
                braces--;
            }
        }
        if (interpolation) throw new Error("Unterminated template interpolation");
    }
    code();
    return out;
}

function matching(list, start, open = list[start]?.value, close = ({"{": "}", "(": ")", "[": "]", "<": ">"})[open]) {
    if (!close) throw new Error("Unsupported delimiter " + open);
    let depth = 0;
    for (let i = start; i < list.length; i++) {
        if (list[i].kind === "string" || list[i].kind === "regexp") continue;
        if (list[i].value === open) depth++;
        if (list[i].value === close && --depth === 0) return i;
    }
    throw new Error("Unbalanced " + open + " at " + list[start]?.start);
}

function activeCpp(source) {
    // The audited target is the Windows Player. Literal-disabled branches and
    // unknown configuration branches cannot prove that a binding is compiled.
    const directives = new Set(tokens(source, {cpp: true}).filter(token => token.value === "#").map(token => token.start));
    const stack = [];
    let active = true, offset = 0;
    return source.split(/(?<=\n)/).map(line => {
        const match = /^(\s*)#\s*(if|ifdef|ifndef|elif|else|endif)\b([^\r\n]*)/.exec(line);
        const directive = match && directives.has(offset + match[1].length);
        const visible = active;
        if (directive) {
            const operation = match[2], expression = match[3].trim();
            const condition = value => value === "0" ? false : value === "1" || /^(?:defined\s*\(\s*_WIN32\s*\)|defined\s+_WIN32)$/.test(value) ? true : null;
            if (["if", "ifdef", "ifndef"].includes(operation)) {
                let known = operation === "if" ? condition(expression) : expression === "_WIN32" ? operation === "ifdef" : null;
                stack.push({parent: active, known, taken: known === true});
                active = active && known === true;
            } else {
                const state = stack.at(-1);
                if (!state) throw new Error("Unbalanced C++ conditional directive");
                if (operation === "endif") { active = state.parent; stack.pop(); }
                else if (operation === "else") active = state.parent && state.known !== null && !state.taken;
                else {
                    const next = condition(expression);
                    active = state.parent && state.known !== null && !state.taken && next === true;
                    state.known = state.known === null || next === null ? null : next;
                    state.taken ||= active;
                }
            }
        }
        offset += line.length;
        return visible && !directive ? line : line.replace(/[^\r\n]/g, " ");
    }).join("");
}

function declarationMembers(body) {
    const own = new Set(), statics = new Set(), memberTypes = new Map();
    const modifiers = new Set(["static", "readonly", "public", "private", "protected", "abstract", "override", "declare", "async", "get", "set"]);
    let i = 0;
    while (i < body.length) {
        while ([";", ","].includes(body[i]?.value)) i++;
        if (i >= body.length) break;
        let isStatic = false, hidden = false;
        while (modifiers.has(body[i]?.value) &&
               (!["get", "set"].includes(body[i].value) || body[i + 1]?.kind === "identifier")) {
            isStatic ||= body[i].value === "static";
            hidden ||= ["private", "protected"].includes(body[i].value);
            i++;
        }
        const name = body[i]?.value, named = body[i]?.kind === "identifier";
        if (named && !hidden && name !== "constructor") (isStatic ? statics : own).add(name);
        const begin = i;
        while (i < body.length && ![";", ","].includes(body[i].value)) {
            if (["{", "(", "[", "<"].includes(body[i].value)) i = matching(body, i) + 1;
            else i++;
        }
        if (named && body[begin + 1]?.value === ":" && body[begin + 2]?.kind === "identifier")
            memberTypes.set(name, body[begin + 2].value);
        i++;
    }
    return {own, statics, memberTypes};
}

function declarations(source) {
    const list = tokens(source), result = new Map();
    for (let i = 0; i < list.length; i++) {
        if (list[i].value !== "export") continue;
        let k = i + 1;
        if (list[k]?.value === "abstract") k++;
        const kind = list[k]?.value;
        if (!["class", "interface"].includes(kind)) continue;
        const name = list[++k]?.value;
        if (!name) throw new Error("Unnamed exported declaration");
        k++;
        if (list[k]?.value === "<") k = matching(list, k) + 1;
        const parents = [];
        while (k < list.length && list[k].value !== "{") {
            if (list[k].value === "extends") {
                do {
                    k++;
                    if (list[k]?.kind !== "identifier") throw new Error("Unsupported declaration inheritance: " + name);
                    parents.push(list[k++].value);
                    if (list[k]?.value === "<") k = matching(list, k) + 1;
                } while (list[k]?.value === ",");
            } else k++;
        }
        const end = matching(list, k);
        result.set(name, {kind, parents, ...declarationMembers(list.slice(k + 1, end))});
        i = end;
    }
    return result;
}

function inheritedMembers(inventory, name, kind, seen = new Set()) {
    if (seen.has(name)) throw new Error("Cyclic declaration inheritance at " + name);
    const value = inventory.get(name);
    if (!value) return new Set();
    seen.add(name);
    const result = new Set(value[kind]);
    for (const parent of value.parents)
        for (const member of inheritedMembers(inventory, parent, kind, new Set(seen))) result.add(member);
    return result;
}

function memberChain(list, start) {
    let i = start, route = list[i]?.value;
    while (i + 1 < list.length) {
        if ([".", "?."].includes(list[i + 1].value) && list[i + 2]?.kind === "identifier") {
            route += "." + list[i + 2].value; i += 2;
        } else if ((list[i + 1].value === "[" || (list[i + 1].value === "?." && list[i + 2]?.value === "["))) {
            const open = list[i + 1].value === "[" ? i + 1 : i + 2;
            if (list[open + 1]?.kind !== "string" || list[open + 2]?.value !== "]")
                return {route, end: i, dynamic: list[open + 1]?.value, dynamicEnd: matching(list, open)};
            route += "." + list[open + 1].value; i = open + 2;
        } else break;
    }
    return {route, end: i};
}

function engineReferences(source) {
    const list = tokens(source), refs = [];
    for (let i = 0; i < list.length; i++) {
        if (list[i].kind !== "identifier" || list[i].value !== "engine" || [".", "?."].includes(list[i - 1]?.value)) continue;
        const chain = memberChain(list, i);
        if (chain.route === "engine") continue;
        let next = (chain.dynamicEnd ?? chain.end) + 1;
        if (list[next]?.value === "?." && list[next + 1]?.value === "(") next++;
        const call = list[next]?.value === "(";
        // typeof a computed child does not probe the parent namespace.
        const probe = !chain.dynamic && list[i - 1]?.value === "typeof";
        let route = chain.dynamic && call ? chain.route + ".<dynamic:" + chain.dynamic + ">" : chain.route;
        if (route === "engine.call" && call) {
            if (list[next + 1]?.kind === "string" && list[next + 2]?.value === "," && list[next + 3]?.kind === "string")
                route = list[next + 1].value + "." + list[next + 3].value;
            else route = "engine.call.<dynamic>";
        }
        refs.push({route, call, probe, dynamic: chain.dynamic, start: list[i].start, line: source.slice(0, list[i].start).split("\n").length});
        // Keep nested computed expressions visible to the outer scan too.
        i = chain.end;
    }
    return {refs, tokens: list};
}

// Evaluate only the literal if/return language used by the C++ grouping
// function. A new operator or control construct fails closed for review.
function capabilityGroup(source) {
    const list = tokens(source, {cpp: true});
    const begin = list.findIndex((t, i) => t.value === "script_capability_group" && list[i + 1]?.value === "(");
    if (begin < 0) throw new Error("Missing script_capability_group");
    let i = matching(list, begin + 1) + 1;
    if (list[i]?.value === "noexcept") i++;
    function value() {
        if (list[i]?.value === "(") { i++; const expr = expression(); expect(")"); return expr; }
        const t = list[i++];
        if (t?.kind === "string") return env => t.value;
        if (["capability", "method"].includes(t?.value)) return env => env[t.value];
        throw new Error("Unsupported native group expression: " + t?.value);
    }
    function equality() {
        let left = value();
        if (["==", "!="].includes(list[i]?.value)) {
            const op = list[i++].value, a = left, right = value();
            left = env => op === "==" ? a(env) === right(env) : a(env) !== right(env);
        }
        return left;
    }
    function and() { let left = equality(); while (list[i]?.value === "&&") { i++; const a = left, b = equality(); left = env => a(env) && b(env); } return left; }
    function expression() { let left = and(); while (list[i]?.value === "||") { i++; const a = left, b = and(); left = env => a(env) || b(env); } return left; }
    function expect(value) { if (list[i++]?.value !== value) throw new Error("Expected " + value + " in native grouping function"); }
    function statement() {
        if (list[i]?.value === "{") {
            i++; const statements = [];
            while (list[i]?.value !== "}") statements.push(statement());
            i++;
            return env => { for (const next of statements) { const result = next(env); if (result !== undefined) return result; } };
        }
        if (list[i]?.value === "if") {
            i++; expect("("); const condition = expression(); expect(")"); const yes = statement();
            const no = list[i]?.value === "else" ? (i++, statement()) : () => undefined;
            return env => condition(env) ? yes(env) : no(env);
        }
        if (list[i]?.value === "return") { i++; const result = value(); expect(";"); return env => result(env); }
        throw new Error("Unsupported native grouping statement: " + list[i]?.value);
    }
    const evaluate = statement();
    return (capability, method) => {
        const result = evaluate({capability, method});
        if (typeof result !== "string" || !/^engine(?:\.[A-Za-z_$][\w$]*)+$/.test(result)) throw new Error("Native group did not resolve to a namespace");
        return result;
    };
}

module.exports = {tokens, matching, activeCpp, declarationMembers, declarations, inheritedMembers, memberChain, engineReferences, capabilityGroup};
