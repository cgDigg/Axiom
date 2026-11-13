'use strict';

// A small, buffer-only index. It never invokes the compiler or executes imports.
const keywords = 'func value const static inline class enum namespace import dimport export from public private protected friend extends return if elif else compif switch case default loop while for break continue pass try catch throw asm init override free operator and or not'.split(' ');
const types = 'int float bool byte str string void auto List handle fhandle container gc'.split(' ');
const modifiers = new Set('public private protected const static inline override'.split(' '));
const word = text => /^[A-Za-z_][A-Za-z_0-9]*$/.test(text || '');
const functionModifiers = ['public', 'private', 'override', 'static', 'inline', 'const', 'operator'];

function headerSuggestions(prior, visible, scalarOnly) {
  let begin = prior.length - 1;
  while (begin >= 0 && ![';', '{', '}', '(', ')'].includes(prior[begin].text)) --begin;
  const statement = prior.slice(begin + 1);
  const declaration = statement.findIndex(t => ['func', 'function', 'method'].includes(t.text));
  if (declaration < 0) return null;
  const colon = statement.findIndex((t, i) => i > declaration && t.text === ':');
  if (colon < 0) return null;
  const header = statement.slice(colon + 1).map(t => t.text);
  const used = new Set(header.filter(t => functionModifiers.includes(t)));
  const typeTokens = header.filter(t => !used.has(t));
  const inGeneric = typeTokens.filter(t => t === '<').length > typeTokens.filter(t => t === '>').length;
  const result = [];
  if (!inGeneric && !scalarOnly) {
    const hasAccess = ['public', 'private', 'override'].some(t => used.has(t));
    for (const label of functionModifiers) {
      if (used.has(label)) continue;
      if (['public', 'private', 'override'].includes(label) && hasAccess) continue;
      if (['private', 'override'].includes(label) && used.has('static')) continue;
      if (label === 'static' && (used.has('private') || used.has('override'))) continue;
      result.push({ label, kind: 14, detail: 'Function modifier (any order)' });
    }
  }
  if (!typeTokens.length || inGeneric) {
    result.push(...(scalarOnly ? ['int', 'float', 'bool', 'byte', 'str', 'void'] : types.filter(t => t !== 'auto'))
      .map(label => ({ label, kind: 7, detail: 'Function return type' })));
    if (!scalarOnly) result.push(...visible.filter(s => s.kind === 7 || s.kind === 13));
  }
  return result;
}

function lex(text) {
  const tokens = [], opaque = [];
  let i = 0;
  function string(interpolated) {
    const start = i, quote = interpolated ? '"' : text[i];
    i += interpolated ? 2 : 1;
    tokens.push({ text: '<string>', start, end: i });
    let segment = start;
    while (i < text.length) {
      if (text[i] === '\\') { i = Math.min(i + 2, text.length); continue; }
      if (text[i] === quote) {
        opaque.push({ start: segment, end: ++i, open: false });
        return;
      }
      if (interpolated && (text.startsWith('{{', i) || text.startsWith('}}', i))) { i += 2; continue; }
      if (interpolated && text[i] === '{') {
        opaque.push({ start: segment, end: ++i, open: false });
        if (!code(true)) return;
        segment = i;
        tokens.push({ text: '<interpolation-end>', start: i, end: i + 1 });
        ++i;
        continue;
      }
      ++i;
    }
    opaque.push({ start: segment, end: i, open: true });
  }
  function code(expression = false) {
    let braces = 0;
    while (i < text.length) {
      const start = i, c = text[i];
      if (expression && c === '}' && braces === 0) return true;
      if (/\s/.test(c)) { ++i; continue; }
      if (c === '#' || (text.startsWith('//', i) && text[i + 2] !== '=')) {
        while (i < text.length && text[i] !== '\n') ++i;
        opaque.push({ start, end: i, open: true });
        continue;
      }
      if (text.startsWith('$"', i)) { string(true); continue; }
      if (c === '"' || c === "'") { string(false); continue; }
      if (c === '{') ++braces;
      if (c === '}') --braces;
      const number = /^(?:0[xX][A-Za-z_0-9]*|(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)[A-Za-z_0-9]*)/.exec(text.slice(i));
      if (number) {
        i += number[0].length;
        tokens.push({ text: number[0], start, end: i });
        // Even a half-written or malformed literal is not an identifier prefix.
        opaque.push({ start, end: i, open: true });
        continue;
      }
      const match = /^(?:[A-Za-z_][A-Za-z_0-9]*|::|\/\/=)/.exec(text.slice(i));
      i += match ? match[0].length : 1;
      tokens.push({ text: text.slice(start, i), start, end: i });
    }
    return false;
  }
  code();
  return { tokens, opaque };
}

function index(tokens, length) {
  const root = { start: 0, end: length + 1, depth: 0, kind: 'root' };
  const scopes = [root], bodies = new Map(), symbols = [];
  let scope = root;
  for (let i = 0; i < tokens.length; ++i) {
    const t = tokens[i];
    t.scope = scope;
    if (t.text === '{') {
      scope = { parent: scope, start: t.end, end: length + 1, depth: scope.depth + 1 };
      scopes.push(scope); bodies.set(i, scope);
    } else if (t.text === '}' && scope.parent) { scope.end = t.start; scope = scope.parent; }
  }
  const type = list => list.filter(t => !modifiers.has(t.text)).map(t => t.text).join('');
  const add = (token, kind, detail, target = token.scope, extra = {}) => {
    if (word(token?.text)) symbols.push({ label: token.text, kind, detail, scope: target, start: token.start, ...extra });
  };
  for (let i = 0; i < tokens.length; ++i) {
    const t = tokens[i], name = tokens[i + 1];
    if (['class', 'enum', 'namespace', 'space'].includes(t.text) && word(name?.text)) {
      const kind = t.text === 'class' ? 7 : t.text === 'enum' ? 13 : 9;
      add(name, kind, `${t.text} ${name.text}`);
      let j = i + 2;
      while (tokens[j] && !['{', ';', '}'].includes(tokens[j].text)) ++j;
      if (bodies.has(j)) Object.assign(bodies.get(j), { kind: t.text, name: name.text });
    }
    if (['import', 'dimport'].includes(t.text) && word(name?.text)) {
      add(name, 9, `library ${name.text}`);
      add({ ...name, text: `lib_${name.text}` }, 9, `library qualifier lib_${name.text}$`);
      if (t.text === 'dimport') {
        let j = i + 2;
        while (tokens[j] && !['{', ';', '}'].includes(tokens[j].text)) ++j;
        if (bodies.has(j)) Object.assign(bodies.get(j), { kind: 'library', name: name.text });
      }
    }
    if (['func', 'function', 'method'].includes(t.text) && word(name?.text)) {
      let open = i + 2;
      while (tokens[open] && !['(', ';', '{', '}'].includes(tokens[open].text)) ++open;
      if (tokens[open]?.text !== '(') continue;
      let close = open + 1, depth = 1;
      for (; tokens[close]; ++close) {
        if (tokens[close].text === '(') ++depth;
        if (tokens[close].text === ')' && --depth === 0) break;
      }
      if (!tokens[close]) continue;
      const signature = tokens.slice(i + 1, close + 1).map(x => x.text).join(' ');
      const access = tokens.slice(i + 2, open).find(x => ['private', 'protected'].includes(x.text))?.text;
      add(name, t.scope.kind === 'class' ? 2 : 3, signature, t.scope, { access });
      const body = bodies.get(close + 1);
      if (body) body.kind = 'function';
      let begin = open + 1, generic = 0;
      for (let j = begin; j <= close; ++j) {
        if (tokens[j].text === '<') ++generic;
        if (tokens[j].text === '>') --generic;
        if (j !== close && (tokens[j].text !== ',' || generic !== 0)) continue;
        const segment = tokens.slice(begin, j), colon = segment.findIndex(x => x.text === ':');
        const param = colon >= 0 ? segment[colon - 1] : segment.at(-1);
        const paramType = type(colon >= 0 ? segment.slice(colon + 1) : segment.slice(0, -1));
        if (body && paramType) add(param, 6, `parameter ${param?.text}: ${paramType}`, body, { type: paramType });
        begin = j + 1;
      }
    }
    if (['value', 'const'].includes(t.text) && word(name?.text) && tokens[i + 2]?.text === ':') {
      let end = i + 3;
      while (tokens[end] && !['=', ';', '{', '}'].includes(tokens[end].text)) ++end;
      const declaration = tokens.slice(i + 3, end), declaredType = type(declaration);
      const inferred = declaredType === 'auto' && word(tokens[end + 1]?.text) && tokens[end + 2]?.text === '(' ? tokens[end + 1].text : declaredType;
      const constant = t.text === 'const' || declaration.some(x => x.text === 'const');
      add(name, constant ? 21 : t.scope.kind === 'class' ? 5 : 6,
        `${constant ? 'const ' : ''}${name.text}: ${declaredType}`, t.scope, {
        type: inferred, access: declaration.find(x => ['private', 'protected'].includes(x.text))?.text
      });
    }
  }
  return { root, scopes, symbols };
}

function complete(text, position, languageId = 'axiom') {
  const lines = text.split('\n');
  if (!position || position.line < 0 || position.line >= lines.length || position.character < 0) return [];
  const line = lines[position.line].replace(/\r$/, '');
  const character = Math.min(position.character, line.length);
  const offset = lines.slice(0, position.line).reduce((n, l) => n + l.length + 1, 0) + character;
  const { tokens, opaque } = lex(text);
  if (opaque.some(r => offset > r.start && (offset < r.end || (offset === r.end && r.open)))) return [];
  const prefix = /[A-Za-z_][A-Za-z_0-9]*$/.exec(line.slice(0, character))?.[0] || '';
  const start = offset - prefix.length;
  const prior = tokens.filter(t => t.end <= start);
  const separator = prior.at(-1)?.text;
  const receiver = prior.at(-2)?.text;
  const { scopes, symbols } = index(tokens, text.length);
  const current = scopes.filter(s => s.start <= offset && offset <= s.end).sort((a, b) => b.depth - a.depth)[0];
  const ancestors = new Set();
  for (let s = current; s; s = s.parent) ancestors.add(s);
  const visible = symbols.filter(s => ancestors.has(s.scope) && (s.scope.kind !== 'function' && s.scope.kind !== undefined || s.start < start));
  const header = headerSuggestions(prior, visible, languageId === 'axiom-interface' || [...ancestors].some(s => s.kind === 'library'));
  let candidates;
  if (header !== null) candidates = header;
  else if (separator === '.' || separator === '::' || separator === '$') {
    candidates = [];
    const variable = visible.filter(s => s.label === receiver && s.type).sort((a, b) => b.scope.depth - a.scope.depth || b.start - a.start)[0];
    if (separator === '.' && variable?.type.endsWith('?')) {
      candidates.push({ label: 'value', kind: 10, detail: `readonly ${variable.type.slice(0, -1)}; checks None` },
        { label: 'has_value', kind: 10, detail: 'readonly bool; tests for None' });
    } else {
      const owner = receiver === 'self'
        ? [...ancestors].find(s => s.kind === 'class')
        : scopes.find(s => (separator === '.' ? s.kind === 'class' && s.name === variable?.type
          : s.name === (separator === '$' ? receiver?.replace(/^lib_/, '') : receiver) && ['namespace', 'space', 'library'].includes(s.kind)));
      if (owner) candidates = symbols.filter(s => s.scope === owner && (!s.access || ancestors.has(owner)));
    }
  } else if (prior.at(-1)?.text === '@') {
    candidates = 'debug hot unhot like unlike'.split(' ').map(label => ({ label, kind: 14, detail: 'Axiom annotation' }));
  } else {
    const declaration = languageId === 'axiom-interface';
    candidates = [...visible,
      ...(declaration ? ['func'] : keywords).map(label => ({ label, kind: 14, detail: 'Axiom keyword' })),
      ...(declaration ? ['int', 'float', 'bool', 'byte', 'str', 'void'] : types).map(label => ({ label, kind: 7, detail: 'Axiom type' })),
      ...(declaration ? [] : ['true', 'false', 'None', 'null', 'self']).map(label => ({ label, kind: 12, detail: 'Axiom language value' })),
      ...(declaration ? [] : [{ label: 'NullReferenceException', kind: 7, detail: 'Built-in Error subclass' }])];
  }
  const unique = new Map();
  for (const candidate of candidates.sort((a, b) => (b.scope?.depth ?? -1) - (a.scope?.depth ?? -1))) {
    if (candidate.label.startsWith(prefix) && !unique.has(candidate.label)) unique.set(candidate.label, candidate);
  }
  const range = { start: { line: position.line, character: character - prefix.length },
    end: { line: position.line, character: character + (/^[A-Za-z_0-9]*/.exec(line.slice(character))?.[0].length || 0) } };
  return [...unique.values()].sort((a, b) => a.label.localeCompare(b.label)).map(({ label, kind, detail }) => ({
    label, kind, detail, textEdit: { range, newText: label }
  }));
}

module.exports = { complete };
